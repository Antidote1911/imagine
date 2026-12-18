// Tests du cœur (sans Qt) : tuiles, fusion, pinceau, historique, calques déplacés, sélection, format de fichier, remplissages, pyramide
// d'affichage, géométrie.
#include "core/adjustnative.h"
#include "core/matchfont.h"
#include "core/variables.h"
#include "core/blendnative.h"
#include "core/colormanage.h"
#include "core/movepixels.h"
#include "core/paintnative.h"
#include "core/pyramid.h"
#include "core/colormode.h"
#include "core/imagefile.h"
#include "core/cropframe.h"
#include "core/smartobject.h"
#include "core/psd/enginedata.h"
#include "core/psd/psdmap.h"
#include "core/translate.h"
#include "core/plugin.h"
#include "core/json.h"
#include "wasmbuilder.h"
#include "ffbuilder.h"
#include "core/filterfactory.h"
#include "core/artboard.h"
#include "core/frame.h"
#include "core/pdfexport.h"
#include "core/pdfimport.h"
#include "core/pdfwriter.h"
#include "core/layercomps.h"
#include "core/actions.h"
#include "core/swatchfile.h"
#include <chrono>
#include <set>
#include <filesystem>
#include <fstream>
#include "core/lutexport.h"
#include "core/pathexport.h"
#include "core/stack.h"
#include "core/renderart.h"
#include "core/stylepresets.h"
#include "core/psd/asl.h"
#include "core/psd/grd.h"
#include "core/psd/vogk.h"
#include "core/align.h"
#include "core/guides.h"
#include "core/heal.h"
#include "core/inpaint.h"
#include "core/histogram.h"
#include "core/readout.h"
#include "core/gradientpresets.h"
#include "core/pattern.h"
#include "core/arthistory.h"
#include "core/magnetic.h"
#include "core/mixer.h"
#include "core/perspective.h"
#include "core/projection.h"
#include "core/warp.h"
#include "core/scancrop.h"
#include "core/seamcarve.h"
#include "core/gif.h"
#include "core/printlayout.h"
#include "core/pngtext.h"
#include "core/layercss.h"
#include "core/layersvg.h"
#include "core/toolbarpreset.h"
#include "core/path.h"
#include "core/shapes.h"
#include "core/shapelibrary.h"
#include "core/objectselect.h"
#include "core/selectbrush.h"
#include "core/maxflow.h"
#include "core/quickselect.h"
#include "core/brush.h"
#include "core/brushpresets.h"
#include "core/symmetry.h"
#include "core/document.h"
#include "core/fileformat.h"
#include "core/filter.h"
#include "core/filtergallery.h"
#include "core/puppet.h"
#include "core/refineedge.h"
#include "core/trap.h"
#include "core/perspectivewarp.h"
#include "core/retouch.h"
#include "core/fill.h"
#include "core/movepixels.h"
#include "core/geometry.h"
#include "core/measure.h"
#include "core/layermask.h"
#include "core/transform.h"
#include "core/history.h"
#include "core/pyramid.h"
#include "core/selectmodify.h"
#include "core/matting.h"
#include "core/applyimage.h"
#include "core/colorrange.h"
#include "core/adjust.h"
#include "core/exif.h"
#include "core/autoalign.h"
#include "core/direct.h"
#include "core/focusstack.h"
#include "core/panorama.h"
#include "core/lens.h"
#include "core/liquify.h"
#include "core/proof.h"

#include <clocale>
#include <cmath>
#include <limits>
#include <numbers>
#include <cstring>
#include <cstdio>
#include <functional>
#include <cstdlib>
#include <map>
#include <sstream>
#include <vector>

using namespace img;

static int failures = 0;
#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            std::printf("ÉCHEC %s:%d : %s\n", __FILE__, __LINE__, #cond); \
            ++failures; \
        } \
    } while (0)

static Rgba8 compositeAt(const Document& d, int x, int y)
{
    uint8_t px[4];
    d.composite({x, y, 1, 1}, px, 4);
    return {px[0], px[1], px[2], px[3]};
}

static void testTiles()
{
    TileBuffer a;
    CHECK(a.allocatedTiles() == 0 && a.bounds().empty());
    a.fillRect({0, 0, 600, 300}, {255, 255, 255, 255});
    CHECK(a.allocatedTiles() == 6);
    CHECK(a.tile(0, 0) == a.tile(1, 0));  // tuiles entièrement couvertes : une seule tuile partagée
    CHECK(a.tile(2, 0) != a.tile(0, 0));  // tuile du bord : remplie en partie
    CHECK(a.pixel(599, 299).a == 255 && a.pixel(600, 299).a == 0);
    TileBuffer b = a; // copie légère
    b.writable(0, 0).at(5, 5)[0] = 10;
    CHECK(a.pixel(5, 5).r == 255); // l'original n'a pas bougé
    CHECK(b.pixel(5, 5).r == 10);
    CHECK(a.tile(1, 0) == b.tile(1, 0)); // tuiles intactes toujours partagées

    // Aller-retour d'un rectangle à cheval sur quatre tuiles, en coordonnées négatives
    std::vector<uint8_t> in(20 * 20 * 4), out(20 * 20 * 4);
    for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<uint8_t>(i * 7);
    TileBuffer c;
    c.writeRect({-10, -10, 20, 20}, in.data(), 80);
    c.readRect({-10, -10, 20, 20}, out.data(), 80);
    CHECK(in == out);
    CHECK(c.allocatedTiles() == 4);
    CHECK((c.bounds() == Rect{-256, -256, 512, 512}));
    CHECK(c.pixel(-10, -10).r == in[0] && c.pixel(-11, -10).a == 0);
    c.fillRect({-256, -256, 256, 256}, {}); // effacer une tuile entière la retire
    CHECK(c.allocatedTiles() == 3);
}

static void testBlend()
{
    Document d(64, 64);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("rouge");
    d.layer(1).pixels.fillRect(d.bounds(), {255, 0, 0, 255});
    CHECK((compositeAt(d, 3, 3) == Rgba8{255, 0, 0, 255}));

    d.layer(1).opacity = 128;
    const Rgba8 half = compositeAt(d, 3, 3);
    CHECK(half.r == 255 && half.g == 127 && half.a == 255);

    d.layer(1).opacity = 255;
    d.layer(1).blend = BlendMode::Multiply;
    d.layer(0).pixels.fillRect(d.bounds(), {128, 128, 128, 255});
    const Rgba8 mul = compositeAt(d, 3, 3);
    CHECK(mul.r == 128 && mul.g == 0 && mul.b == 0);

    d.layer(1).visible = false;
    CHECK(compositeAt(d, 3, 3).g == 128);

    // Fusion vers le bas : même résultat que la fusion à l'affichage
    d.layer(1).visible = true;
    CHECK(d.mergeDown(1));
    CHECK(d.layerCount() == 1);
    CHECK((compositeAt(d, 3, 3) == mul));
}

// Un pixel opaque s fusionné sur un pixel opaque b
static Rgba8 blendOne(BlendMode m, Rgba8 b, Rgba8 s, uint8_t opacity = 255)
{
    uint8_t d[4] = {b.r, b.g, b.b, b.a}, src[4] = {s.r, s.g, s.b, s.a};
    blendRow(d, src, 1, opacity, m);
    return {d[0], d[1], d[2], d[3]};
}

static bool near(Rgba8 a, Rgba8 b)
{
    const auto n = [](int x, int y) { return std::abs(x - y) <= 1; };
    return n(a.r, b.r) && n(a.g, b.g) && n(a.b, b.b) && n(a.a, b.a);
}

// Couleur plus sombre, Couleur plus claire : luminosités comparées en niveaux entiers, la base gagne à égalité
// (bandes mesurées par PhotoCraft dans Photoshop)
static void testDarkerLighterLevels()
{
    using Rgb = std::array<float, 3>;
    const auto rgb8 = [](int r, int g, int b) { return Rgb{r / 255.0f, g / 255.0f, b / 255.0f}; };
    // 1 : la source est prise par Couleur plus sombre ; 2 : par Couleur plus claire
    const auto taken = [](const Rgb& base, const Rgb& source) {
        return (blendColors(BlendMode::DarkerColor, base, source) == source ? 1 : 0) + (blendColors(BlendMode::LighterColor, base, source) == source ? 2 : 0);
    };
    const Rgb grey = rgb8(128, 128, 128), orange = rgb8(200, 100, 50);
    CHECK(taken(grey, rgb8(77, 139, 202)) == 1 && taken(grey, rgb8(78, 139, 202)) == 0);
    CHECK(taken(grey, rgb8(79, 140, 201)) == 0 && taken(grey, rgb8(80, 140, 201)) == 2);
    CHECK(taken(orange, rgb8(69, 135, 206)) == 1 && taken(orange, rgb8(69, 136, 206)) == 0);
    CHECK(taken(orange, rgb8(71, 136, 205)) == 0 && taken(orange, rgb8(71, 137, 205)) == 2);
    // 109,5 niveaux descend à 109 : le gris 110 est plus clair ; 109,54 monte à 110 : égalité
    CHECK(taken(rgb8(153, 105, 15), rgb8(110, 110, 110)) == 2 && taken(rgb8(154, 104, 18), rgb8(110, 110, 110)) == 0);
    // Un fond fractionnaire garde ses couches : 75,3 niveaux, sous les 76,5 du rouge
    CHECK(taken({0, 0.38636842f, 0.61363155f}, {1, 0, 0}) == 2);
}

// Couleur plus foncée et plus claire : luminosités entières, la base gagne à égalité (valeurs de PhotoCraft)
static void testColorCompareTies()
{
    const Rgba8 gray{128, 128, 128, 255}, base{200, 100, 50, 255};
    const auto darker = [](Rgba8 b, Rgba8 s) { return blendOne(BlendMode::DarkerColor, b, s); };
    const auto lighter = [](Rgba8 b, Rgba8 s) { return blendOne(BlendMode::LighterColor, b, s); };
    CHECK((darker(gray, {77, 139, 202, 255}) == Rgba8{77, 139, 202, 255}));
    for (const Rgba8 tie : {Rgba8{78, 139, 202, 255}, Rgba8{79, 140, 201, 255}}) CHECK(darker(gray, tie) == gray && lighter(gray, tie) == gray);
    CHECK((lighter(gray, {80, 140, 201, 255}) == Rgba8{80, 140, 201, 255}));
    CHECK((lighter({153, 105, 15, 255}, {110, 110, 110, 255}) == Rgba8{110, 110, 110, 255}));
    CHECK((lighter({154, 104, 18, 255}, {110, 110, 110, 255}) == Rgba8{154, 104, 18, 255}));
    CHECK(darker(base, base) == base);
}

// Édition › Atténuer : un mode de fusion ne touche pas les pixels restés hors de la sélection de l'opération
static void testFadeSelection()
{
    Plane before, after, out;
    before.pixels.fillRect({0, 0, 8, 1}, {100, 100, 100, 255});
    after = before;
    after.pixels.fillRect({0, 0, 4, 1}, {200, 200, 200, 255});
    const Mask sel = Mask::rect(8, 1, {0, 0, 4, 1});
    fadePixels(out, before, after, 255, BlendMode::Multiply, sel);
    CHECK(near(out.pixelAt(1, 0), {78, 78, 78, 255}));
    CHECK((out.pixelAt(6, 0) == Rgba8{100, 100, 100, 255}));
    // Fondu à 50 % : chaque pixel est entier
    fadePixels(out, before, after, 128, BlendMode::Dissolve);
    for (int x = 0; x < 4; ++x) CHECK(out.pixelAt(x, 0).r == 100 || out.pixelAt(x, 0).r == 200);
    // Négatif atténué à 37 % dans les modes qui agissent comme le Fond : pixels mesurés sur Photoshop (PhotoCraft #13807)
    const Rgba8 base[3] = {{0, 128, 255, 255}, {64, 200, 64, 255}, {128, 128, 128, 255}};
    Plane b3, a3, o3;
    for (int x = 0; x < 3; ++x) {
        b3.pixels.fillRect({x, 0, 1, 1}, base[x]);
        a3.pixels.fillRect({x, 0, 1, 1}, {uint8_t(255 - base[x].r), uint8_t(255 - base[x].g), uint8_t(255 - base[x].b), 255});
    }
    const std::pair<BlendMode, std::array<std::array<int, 3>, 3>> measured[] = {
        {BlendMode::ColorBurn, {{{0, 99, 255}, {44, 178, 44}, {99, 99, 99}}}},
        {BlendMode::ColorDodge, {{{0, 157, 255}, {88, 217, 88}, {157, 157, 157}}}},
        {BlendMode::VividLight, {{{0, 127, 255}, {78, 186, 78}, {127, 127, 127}}}},
        {BlendMode::HardMix, {{{0, 128, 255}, {63, 200, 63}, {128, 128, 128}}}},
        {BlendMode::Difference, {{{94, 81, 255}, {6, 180, 6}, {81, 81, 81}}}},
    };
    for (const auto& [mode, want] : measured) {
        fadePixels(o3, b3, a3, 94, mode);
        for (int x = 0; x < 3; ++x) {
            const Rgba8 q = o3.pixelAt(x, 0);
            CHECK(std::abs(q.r - want[x][0]) <= 2 && std::abs(q.g - want[x][1]) <= 2 && std::abs(q.b - want[x][2]) <= 2 && q.a == 255);
        }
    }
}

static void testBlendModes()
{
    // Modes séparables (gris : les trois couches identiques), valeurs calculées à la main
    const auto g = [](uint8_t v) { return Rgba8{v, v, v, 255}; };
    CHECK(near(blendOne(BlendMode::LinearBurn, g(200), g(100)), g(45)));
    CHECK(near(blendOne(BlendMode::Subtract, g(200), g(100)), g(100)));
    CHECK(near(blendOne(BlendMode::Divide, g(100), g(200)), g(128)));
    CHECK(near(blendOne(BlendMode::PinLight, g(200), g(50)), g(100)));
    CHECK(near(blendOne(BlendMode::LinearLight, g(100), g(200)), g(245)));
    CHECK(near(blendOne(BlendMode::VividLight, g(200), g(100)), g(185)));
    CHECK(near(blendOne(BlendMode::VividLight, g(200), g(255)), g(255)));
    CHECK(near(blendOne(BlendMode::HardMix, g(200), g(100)), g(255)));
    CHECK(near(blendOne(BlendMode::HardMix, g(50), g(100)), g(0)));

    // Modes non séparables
    const Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255};
    CHECK(near(blendOne(BlendMode::DarkerColor, red, blue), blue));
    CHECK(near(blendOne(BlendMode::LighterColor, red, blue), red));
    CHECK(near(blendOne(BlendMode::Luminosity, red, g(128)), Rgba8{255, 74, 74, 255}));
    CHECK(near(blendOne(BlendMode::Color, g(128), red), Rgba8{255, 74, 74, 255}));
    CHECK(near(blendOne(BlendMode::Hue, g(128), red), g(128))); // pas de saturation dessous : reste gris
    CHECK(near(blendOne(BlendMode::Saturation, red, g(128)), g(77)));

    // Derrière : la peinture ne se voit que là où le calque est transparent ; Effacer : retire selon la couverture
    const Rgba8 clear{0, 0, 0, 0};
    CHECK(near(blendOne(BlendMode::Behind, clear, red), red));
    CHECK(near(blendOne(BlendMode::Behind, blue, red), blue));
    CHECK(near(blendOne(BlendMode::Behind, Rgba8{0, 0, 128, 128}, red), Rgba8{127, 0, 128, 255}));
    CHECK(near(blendOne(BlendMode::Clear, red, blue), clear));
    CHECK(near(blendOne(BlendMode::Clear, red, Rgba8{0, 0, 128, 128}), Rgba8{127, 0, 0, 127}));
    CHECK(needsColorOrTransparency(BlendMode::Behind) && needsColorOrTransparency(BlendMode::Luminosity));
    CHECK(!needsColorOrTransparency(BlendMode::Multiply));

    // Mode du pinceau : produit du rouge sur du gris ; « Derrière » ne change pas un calque opaque
    {
        Plane layer;
        layer.pixels.fillRect({0, 0, 40, 40}, {128, 128, 128, 255});
        BrushSettings b;
        b.size = 10;
        b.hardness = 1;
        b.mode = BlendMode::Multiply;
        BrushStroke stroke(layer, b, {255, 0, 0, 255}, false, {0, 0, 40, 40});
        stroke.begin(20, 20, 1);
        CHECK(near(layer.pixels.pixel(20, 20), Rgba8{128, 0, 0, 255}));
        b.mode = BlendMode::Behind;
        BrushStroke behind(layer, b, {0, 0, 255, 255}, false, {0, 0, 40, 40});
        behind.begin(10, 10, 1);
        CHECK(near(layer.pixels.pixel(10, 10), Rgba8{128, 128, 128, 255}));
        b.mode = BlendMode::Clear;
        BrushStroke clearing(layer, b, {0, 0, 255, 255}, false, {0, 0, 40, 40});
        clearing.begin(30, 30, 1);
        CHECK(layer.pixels.pixel(30, 30).a == 0);
    }

    // Fondu : chaque pixel est soit le calque, soit le dessous ; à 50 %, environ la moitié ; même tirage à chaque fois
    Document d(64, 64);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("noir");
    d.layer(1).pixels.fillRect(d.bounds(), {0, 0, 0, 255});
    d.layer(1).blend = BlendMode::Dissolve;
    d.layer(1).opacity = 128;
    std::vector<uint8_t> a(64 * 64 * 4), b(64 * 64 * 4);
    d.composite(d.bounds(), a.data(), 64 * 4);
    d.composite(d.bounds(), b.data(), 64 * 4);
    CHECK(a == b);
    int black = 0, other = 0;
    for (size_t i = 0; i < a.size(); i += 4) {
        if (a[i] == 0) ++black;
        else if (a[i] != 255) ++other;
    }
    CHECK(other == 0 && black > 64 * 64 * 4 / 10 && black < 64 * 64 * 6 / 10);
    // Le tirage dépend de la position dans le document, pas du découpage du calcul
    std::vector<uint8_t> part(8 * 8 * 4);
    d.composite({20, 30, 8, 8}, part.data(), 8 * 4);
    bool same = true;
    for (int y = 0; y < 8; ++y)
        same = same && std::memcmp(part.data() + y * 32, a.data() + ((30 + y) * 64 + 20) * 4, 32) == 0;
    CHECK(same);

    // Chaque mode se relit tel quel depuis le format natif
    for (int m = 0; m < static_cast<int>(BlendMode::Count); ++m) {
        Document w(8, 8);
        w.addLayer("c");
        w.layer(0).blend = static_cast<BlendMode>(m);
        const std::vector<uint8_t> bytes = encodeDocument(w);
        Document r(1, 1);
        std::string err;
        CHECK(decodeDocument(bytes.data(), bytes.size(), r, err));
        CHECK(r.layer(0).blend == static_cast<BlendMode>(m));
    }
}

static void testPressureOpacity()
{
    // Pression pour l'opacité (règle et mesures de PhotoCraft) : un clic d'un crayon net à la pression 0,1 laisse
    // 10 % ; elle remplace le pilotage et le minimum du Transfert (50 %) ; coupée, le minimum reprend
    const auto click = [](BrushSettings b, float pressure) {
        Plane layer;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 200, 200});
        stroke.begin(100, 100, pressure);
        return static_cast<int>(layer.pixels.pixel(100, 100).a);
    };
    BrushSettings b;
    b.size = 41;
    b.hardness = 1;
    b.aliased = true;
    b.spacing = 0.25f;
    b.pressureSize = false;
    b.smoothing.enabled = false;
    b.transfer.enabled = true;
    b.transfer.opacity.control = BrushControl::PenPressure;
    b.transfer.opacity.minimum = 0.5f;
    b.pressureOpacity = true;
    CHECK(std::abs(click(b, 0.1f) - 26) <= 1);
    CHECK(std::abs(click(b, 0.5f) - 128) <= 2);
    b.pressureOpacity = false;
    CHECK(click(b, 0.1f) >= 139 && click(b, 0.1f) <= 142);
    // Sans Transfert, la pression seule règle l'opacité ; à la souris (pression 1), rien ne change
    b.transfer.enabled = false;
    b.pressureOpacity = true;
    CHECK(std::abs(click(b, 0.5f) - 128) <= 2);
    CHECK(click(b, 1.0f) == 255);
}

static void testLensCorrection()
{
    // Les cas de PhotoCraft
    const Rect frame{0, 0, 200, 100};
    LensCorrection lc;
    lc.distortion = 50;
    const LensMap m(lc, frame);
    const auto centre = m.sample(100, 50);
    CHECK(centre && std::abs(centre->p[0] - 100) < 1e-9 && std::abs(centre->p[1] - 50) < 1e-9);
    const auto corner = m.sample(0, 0);
    CHECK(corner && corner->p[0] > 5 && corner->p[1] > 2); // coussinet corrigé : les coins lisent plus près du centre

    // Grille sur 200 × 100 : sans réglage, l'image ne change pas ; le barillet laisse les coins vides en transparence,
    // remplis en extension de contour et en couleur
    std::vector<uint8_t> src(200 * 100 * 4), out(src.size());
    for (int y = 0; y < 100; ++y)
        for (int x = 0; x < 200; ++x) {
            const uint8_t v = (x % 16 < 2 || y % 16 < 2) ? 230 : 76;
            uint8_t* p = src.data() + (static_cast<size_t>(y) * 200 + x) * 4;
            p[0] = v;
            p[1] = static_cast<uint8_t>(v * 0.8);
            p[2] = static_cast<uint8_t>(v * 0.6);
            p[3] = 255;
        }
    CHECK(LensCorrection{}.identity());
    lensCorrect(src.data(), 200, 100, LensCorrection{}, out.data());
    int worst = 0;
    for (size_t i = 0; i < src.size(); ++i) worst = std::max(worst, std::abs(int(src[i]) - int(out[i])));
    CHECK(worst <= 2);
    LensCorrection neg;
    neg.distortion = -60;
    lensCorrect(src.data(), 200, 100, neg, out.data());
    CHECK(out[3] < 3 && out[(50 * 200 + 100) * 4 + 3] == 255);
    neg.edge = LensEdge::Extension;
    lensCorrect(src.data(), 200, 100, neg, out.data());
    CHECK(out[3] == 255);
    neg.edge = LensEdge::White;
    lensCorrect(src.data(), 200, 100, neg, out.data());
    CHECK(out[0] > 250 && out[1] > 250 && out[3] == 255);

    // Vignetage, aberration chromatique, perspective, redressement, mise à l'échelle auto
    const Rect f2{0, 0, 300, 200};
    LensCorrection v;
    v.vignetteAmount = 100;
    CHECK(std::abs(LensMap(v, f2).sample(150, 100)->gain - 1) < 1e-6 && LensMap(v, f2).sample(1, 1)->gain > 2);
    v.vignetteAmount = -100;
    CHECK(LensMap(v, f2).sample(1, 1)->gain < 0.5f);
    LensCorrection ca;
    ca.redCyan = -100;
    const auto cs = LensMap(ca, f2).sample(10, 10);
    CHECK(cs->pr[0] < cs->p[0]);
    LensCorrection vp;
    vp.vertical = -50;
    const LensMap vm(vp, f2);
    const auto tl = vm.sample(0, 0)->p, tr = vm.sample(300, 0)->p, bl = vm.sample(0, 200)->p, br = vm.sample(300, 200)->p;
    CHECK(tr[0] - tl[0] < br[0] - bl[0]);
    CHECK(std::abs(straightenAngle({0, 0}, {100, 100 * std::tan(5 * std::numbers::pi / 180)}) + 5) < 1e-9);
    CHECK(std::abs(straightenAngle({0, 0}, {3, 100}) - 1.718) < 0.01);
    LensCorrection rot;
    rot.angle = 5;
    const double sc = lensAutoScale(rot, f2);
    CHECK(sc > 105 && sc < 130);
    rot.scale = sc;
    const double x0 = LensMap(rot, f2).sample(0, 0)->p[0];
    CHECK(x0 >= 0 && x0 <= 300);

    // Profils génériques : barillet et fort vignetage au grand-angle, léger coussinet au téléobjectif
    const LensProfile wide = genericLensProfile(16), tele = genericLensProfile(135), mid = genericLensProfile(30);
    CHECK(wide.k1 < -0.05 && tele.k1 > 0 && wide.vignette[0] < tele.vignette[0]);
    CHECK(mid.k1 < -0.025 && mid.k1 > -0.06);
}

static void testWrapMove()
{
    // Les cas de PhotoCraft (Aperçu du motif) sur une zone de 8 × 4
    Document d(8, 4);
    const int i = d.addLayer("motif");
    Layer& l = d.layer(i);
    l.pixels.fillRect({0, 1, 1, 1}, {255, 0, 0, 255});
    l.pixels.fillRect({7, 1, 1, 1}, {0, 0, 255, 255});
    l.pixels.fillRect({-1, 1, 1, 1}, {0, 255, 0, 255}); // hors de la zone
    CHECK(!d.moveLayerWrapped(i, 8, -4)); // une zone entière : rien ne bouge
    CHECK(d.layer(i).pixelAt(0, 1).r == 255);
    CHECK(d.moveLayerWrapped(i, 2, -1));
    CHECK(d.layer(i).pixelAt(2, 0).r == 255 && d.layer(i).pixelAt(2, 0).a == 255); // le rouge revient par le haut
    CHECK(d.layer(i).pixelAt(1, 0).b == 255);                                     // le bleu de x = 7 revient en x = 1
    CHECK(d.layer(i).pixelAt(0, 1).a == 0 && d.layer(i).pixelAt(9, 1).a == 0);
    CHECK(d.layer(i).pixelAt(-1, 1).g == 255); // hors de la zone : resté en place
    CHECK(d.layer(i).x == 0 && d.layer(i).y == 0);
    // Un masque lié suit le bouclage
    d.layer(i).mask.emplace(0);
    d.layer(i).mask->pixels.fillRect({0, 0, 1, 1}, {255, 255, 255, 255});
    CHECK(d.moveLayerWrapped(i, -1, 0));
    CHECK(d.layer(i).mask->value(7, 0) == 255 && d.layer(i).mask->value(0, 0) == 0);
    // Seul, le masque se décale aussi en boucle
    CHECK(d.moveMaskWrapped(i, 1, 0));
    CHECK(d.layer(i).mask->value(0, 0) == 255);
}

static void testExif()
{
    // Un bloc TIFF petit-boutiste : IFD0 (Make, pointeur EXIF), puis l'IFD EXIF (FocalLength 24/1, 35 mm : 38)
    std::vector<uint8_t> t;
    const auto u16 = [&](uint16_t v) { t.push_back(uint8_t(v)); t.push_back(uint8_t(v >> 8)); };
    const auto u32 = [&](uint32_t v) { for (int k = 0; k < 4; ++k) t.push_back(uint8_t(v >> (8 * k))); };
    t = {'I', 'I'};
    u16(42);
    u32(8);
    // IFD0 à 8 : 2 entrées (8 + 2 + 24 + 4 = 38)
    u16(2);
    u16(0x010F); u16(2); u32(6); u32(38);     // Make → 38
    u16(0x8769); u16(4); u32(1); u32(44);     // EXIF → 44
    u32(0);
    for (char c : std::string("Canon")) t.push_back(uint8_t(c));
    t.push_back(0);                           // 38..43
    // IFD EXIF à 44 : 2 entrées (44 + 2 + 24 + 4 = 74)
    u16(2);
    u16(0x920A); u16(5); u32(1); u32(74);     // FocalLength → 74
    u16(0xA405); u16(3); u32(1); u16(38); u16(0);
    u32(0);
    u32(24); u32(1);
    const CameraInfo tiff = readCameraInfo(t);
    CHECK(tiff.make == "Canon" && std::abs(tiff.focal - 24) < 1e-9 && tiff.focal35 == 38 && tiff.bestFocal() == 38);
    // Le même bloc dans un segment APP1 de JPEG
    std::vector<uint8_t> jpg = {0xFF, 0xD8, 0xFF, 0xE0, 0x00, 0x04, 0x00, 0x00, 0xFF, 0xE1};
    const size_t len = t.size() + 8;
    jpg.push_back(uint8_t(len >> 8));
    jpg.push_back(uint8_t(len));
    for (char c : std::string("Exif")) jpg.push_back(uint8_t(c));
    jpg.push_back(0);
    jpg.push_back(0);
    jpg.insert(jpg.end(), t.begin(), t.end());
    jpg.push_back(0xFF);
    jpg.push_back(0xD9);
    const CameraInfo j = readCameraInfo(jpg);
    CHECK(j.focal35 == 38 && std::abs(j.focal - 24) < 1e-9);
    // Rien d'EXIF : tout à zéro ; données tronquées : pas de lecture hors du tampon
    CHECK(readCameraInfo(std::vector<uint8_t>{0xFF, 0xD8, 0xFF, 0xD9}).bestFocal() == 0);
    std::vector<uint8_t> cut(t.begin(), t.begin() + 50);
    CHECK(readCameraInfo(cut).focal == 0);
}

static void testSelectSky()
{
    // Les cas de PhotoCraft : ciel bleu en dégradé au-dessus d'un sol texturé, avec un arbre rond sur un tronc
    const auto make = [](int w, int h, const std::function<std::array<float, 3>(int, int)>& fn) {
        std::vector<std::array<float, 3>> px(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) px[static_cast<size_t>(y) * w + x] = fn(x, y);
        return px;
    };
    const auto samplerOf = [](const std::vector<std::array<float, 3>>& px, int w) {
        return QuickSampler([&px, w](Rect r, std::vector<std::array<float, 4>>& out) {
            out.resize(static_cast<size_t>(r.w) * r.h);
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const auto& p = px[static_cast<size_t>(y + r.y) * w + x + r.x];
                    out[static_cast<size_t>(y) * r.w + x] = {p[0], p[1], p[2], 1};
                }
        });
    };
    const auto at = [](const std::optional<QuickRegion>& r, int x, int y) {
        if (!r || !r->bounds.contains(x, y)) return 0.0f;
        return r->coverage[static_cast<size_t>(y - r->bounds.y) * r->bounds.w + (x - r->bounds.x)] / 255.0f;
    };
    {
        const int w = 160, h = 100, horizon = h * 3 / 5;
        const auto px = make(w, h, [&](int x, int y) -> std::array<float, 3> {
            const float cx = w * 0.7f, cy = h * 0.35f, rr = h * 0.18f;
            const bool crown = std::hypot(x - cx, y - cy) < rr;
            const bool trunk = std::abs(x - cx) < 3 && y > cy && y < horizon;
            const float n = (static_cast<float>((x * 7919 + y * 104729) % 97) / 97.0f - 0.5f) * 0.25f;
            if (crown) return {0.1f + n * 0.5f, 0.35f + n, 0.1f + n * 0.5f};
            if (trunk) return {0.3f + n * 0.3f, 0.2f, 0.1f};
            if (y < horizon) {
                const float t = static_cast<float>(y) / horizon;
                return {0.25f + 0.4f * t, 0.5f + 0.3f * t, 0.9f + 0.05f * t};
            }
            return {0.35f + n, 0.3f + n, 0.15f + n * 0.5f};
        });
        const auto r = selectSky(samplerOf(px, w), w, h);
        CHECK(r.has_value());
        CHECK(at(r, 10, 5) > 0.9f);   // ciel en haut à gauche
        CHECK(at(r, 80, 50) > 0.9f);  // ciel près de l'horizon
        CHECK(at(r, 10, 80) < 0.1f);  // sol
        CHECK(at(r, 112, 35) < 0.1f); // couronne de l'arbre
        CHECK(r && r->bounds.bottom() <= 64);
    }
    {
        // Sol seul : pas de ciel
        const auto px = make(64, 64, [](int x, int y) -> std::array<float, 3> {
            const float n = (static_cast<float>((x * 7919 + y * 104729) % 97) / 97.0f - 0.5f) * 0.3f;
            return {0.35f + n, 0.3f + n, 0.12f};
        });
        CHECK(!selectSky(samplerOf(px, 64), 64, 64));
    }
    {
        // Ciel couvert
        const auto px = make(64, 64, [](int, int y) -> std::array<float, 3> { return y < 30 ? std::array<float, 3>{0.85f, 0.86f, 0.88f} : std::array<float, 3>{0.2f, 0.3f, 0.1f}; });
        const auto r = selectSky(samplerOf(px, 64), 64, 64);
        CHECK(at(r, 30, 10) > 0.9f && at(r, 30, 50) < 0.1f);
    }
    {
        // Ciel vu par deux ouvertures d'une arche sombre, aucune ne touchant un bord
        const auto px = make(160, 100, [](int x, int y) -> std::array<float, 3> {
            const bool open = y >= 15 && y < 65 && ((x >= 15 && x < 65) || (x >= 95 && x < 145));
            return open ? std::array<float, 3>{0.35f, 0.6f, 0.95f} : std::array<float, 3>{0.12f, 0.2f, 0.1f};
        });
        const auto r = selectSky(samplerOf(px, 160), 160, 100);
        CHECK(at(r, 40, 30) > 0.9f && at(r, 120, 30) > 0.9f && at(r, 40, 55) > 0.9f);
        CHECK(at(r, 40, 5) < 0.1f && at(r, 80, 30) < 0.1f && at(r, 40, 85) < 0.1f);
    }
    {
        // Un fond de studio blanc n'est pas un ciel ; un ciel bleu jusqu'en bas l'est
        const auto disc = [](int x, int y) { return std::hypot(x - 75.0f, y - 50.0f) < 30; };
        const auto white = make(150, 100, [&](int x, int y) -> std::array<float, 3> { return disc(x, y) ? std::array<float, 3>{0.12f, 0.12f, 0.12f} : std::array<float, 3>{0.95f, 0.95f, 0.94f}; });
        CHECK(!selectSky(samplerOf(white, 150), 150, 100));
        const auto blue = make(150, 100, [&](int x, int y) -> std::array<float, 3> { return disc(x, y) ? std::array<float, 3>{0.12f, 0.3f, 0.1f} : std::array<float, 3>{0.35f, 0.6f, 0.95f}; });
        const auto r = selectSky(samplerOf(blue, 150), 150, 100);
        CHECK(at(r, 5, 95) > 0.9f && at(r, 75, 50) < 0.1f);
    }
    CHECK(skyColourPrior({0.4f, 0.6f, 0.95f}) > 0.8f);
    CHECK(skyColourPrior({0.15f, 0.4f, 0.15f}) < 0.1f);
    CHECK(skyColourPrior({0.9f, 0.9f, 0.92f}) > 0.8f);
}

static void testFocusArea()
{
    // Moitié gauche : un damier fin (net) ; moitié droite : un dégradé lisse (flou)
    const int w = 160, h = 100;
    std::vector<std::array<float, 3>> px(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float v = x < w / 2 ? (((x / 2) + (y / 2)) % 2 ? 0.9f : 0.1f) : 0.3f + 0.4f * static_cast<float>(y) / h;
            px[static_cast<size_t>(y) * w + x] = {v, v, v};
        }
    const auto sharp = focusSharpness(px, w, h, 0);
    CHECK(sharp[static_cast<size_t>(50) * w + 30] > 0.9f && sharp[static_cast<size_t>(50) * w + 130] < 0.05f);
    // Le bruit retire un plancher : une netteté moyenne tombe à zéro
    CHECK(focusSharpness(px, w, h, 1.0f)[static_cast<size_t>(50) * w + 130] == 0.0f);
    const QuickSampler sampler = [&](Rect r, std::vector<std::array<float, 4>>& out) {
        out.resize(static_cast<size_t>(r.w) * r.h);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const auto& p = px[static_cast<size_t>(y + r.y) * w + x + r.x];
                out[static_cast<size_t>(y) * r.w + x] = {p[0], p[1], p[2], 1};
            }
    };
    const auto region = focusArea(sampler, w, h, 0.5f, 0);
    CHECK(region.has_value());
    if (region) {
        const auto at = [&](int x, int y) {
            if (!region->bounds.contains(x, y)) return 0;
            return int(region->coverage[static_cast<size_t>(y - region->bounds.y) * region->bounds.w + (x - region->bounds.x)]);
        };
        CHECK(at(30, 50) == 255 && at(130, 50) == 0);
        CHECK(region->bounds.right() < w * 3 / 4);
    }
    // Une image uniforme n'a rien de net
    std::vector<std::array<float, 3>> flat(px.size(), {0.5f, 0.5f, 0.5f});
    const QuickSampler flatSampler = [&](Rect r, std::vector<std::array<float, 4>>& out) { out.assign(static_cast<size_t>(r.w) * r.h, {0.5f, 0.5f, 0.5f, 1}); };
    CHECK(!focusArea(flatSampler, w, h, 0.5f, 0.3f));
}

static void testLiquify()
{
    // Force du tampon : 1 au centre, 0 au bord, décroissante, à toutes les densités (PhotoCraft)
    for (const double density : {0.0, 0.25, 0.5, 1.0, -3.0, 7.0}) {
        CHECK(liquifyFalloff(0, density) == 1.0);
        CHECK(liquifyFalloff(1, density) == 0.0);
        CHECK(liquifyFalloff(0.98 * 0.98, density) < 0.02);
        double prev = 1;
        for (int k = 1; k <= 100; ++k) {
            const double v = liquifyFalloff(k / 100.0, density);
            CHECK(v <= prev && v >= 0);
            prev = v;
        }
    }
    CHECK(liquifyFalloff(0.5, 1.0) > 0.5 && liquifyFalloff(0.5, 0.0) < 0.2);

    const Rect bounds{0, 0, 96, 64};
    // Déformation avant : la sortie au point d'arrivée lit à gauche
    LiquifyBrush warp;
    warp.size = 40;
    LiquifyField f(bounds, 2);
    CHECK(f.identity());
    f.strokeBegin(warp, 40, 32, 1);
    f.strokeSegment(warp, 40, 32, 52, 32, 1, 1);
    const auto d = f.sample(52, 32);
    CHECK(d[0] < -4 && std::abs(d[1]) < 0.5);

    // Le bord de la forme ne bouge pas (pas de déchirure le long du cercle)
    {
        LiquifyBrush b;
        b.size = 40;
        b.density = 0;
        LiquifyField g(bounds, 1);
        g.strokeBegin(b, 48, 32, 1);
        g.strokeSegment(b, 48, 32, 49, 32, 1, 1);
        CHECK(g.sample(48, 32)[0] < -0.9);
        CHECK(std::abs(g.sample(48 + 19.8, 32)[0]) < 0.03);
    }

    // Le résultat ne dépend pas du découpage du trait
    {
        LiquifyField a(bounds, 2), b(bounds, 2);
        a.strokeBegin(warp, 20, 20, 1);
        a.strokeSegment(warp, 20, 20, 60, 40, 1, 1);
        b.strokeBegin(warp, 20, 20, 1);
        for (int k = 0; k < 8; ++k) b.strokeSegment(warp, 20 + 5.0 * k, 20 + 2.5 * k, 20 + 5.0 * (k + 1), 20 + 2.5 * (k + 1), 1, 1);
        double worst = 0;
        for (size_t n = 0; n < a.displacement().size(); ++n)
            worst = std::max({worst, std::abs(double(a.displacement()[n][0] - b.displacement()[n][0])),
                              std::abs(double(a.displacement()[n][1] - b.displacement()[n][1]))});
        CHECK(worst < 1e-3);
    }

    // Sur les pixels : une colonne blanche suit le trait vers la droite
    Plane plane;
    plane.pixels.fillRect(bounds, {0, 0, 0, 255});
    plane.pixels.fillRect({40, 28, 2, 8}, {255, 255, 255, 255});
    Plane out = plane;
    applyLiquify(out, f);
    int brightest = 0, value = -1;
    for (int x = 30; x < 70; ++x)
        if (out.pixelAt(x, 32).r > value) value = out.pixelAt(x, 32).r, brightest = x;
    CHECK(brightest > 44);
    CHECK(out.pixelAt(90, 5).a == 255 && out.pixelAt(90, 5).r == 0);

    // Reconstruire tout à 100 % rend l'image d'origine
    f.reconstructAll(100);
    CHECK(f.identity());
    Plane same = plane;
    applyLiquify(same, f);
    CHECK(same.pixelAt(41, 32).r == 255 && same.pixelAt(46, 32).r == 0);

    // Outil Reconstruction : réduit le champ
    {
        LiquifyField g(bounds, 2);
        g.strokeBegin(warp, 30, 32, 1);
        g.strokeSegment(warp, 30, 32, 45, 32, 1, 1);
        const float before = g.maxDisplacement();
        LiquifyBrush rec;
        rec.tool = LiquifyTool::Reconstruct;
        rec.size = 80;
        g.strokeBegin(rec, 40, 32, 1);
        for (int k = 0; k < 29; ++k) g.strokeSegment(rec, 40, 32, 40, 32, 1, 1);
        CHECK(g.maxDisplacement() < before * 0.2f);
    }

    // Masque de blocage : la zone bloquée ne bouge pas ; libération, tout masquer, inverser
    {
        LiquifyBrush fr;
        fr.tool = LiquifyTool::Freeze;
        fr.size = 60;
        fr.density = 100;
        LiquifyField g(bounds, 2);
        g.strokeBegin(fr, 40, 32, 1);
        CHECK(g.freezeAt(40, 32) > 0.99f);
        g.strokeBegin(warp, 30, 32, 1);
        g.strokeSegment(warp, 30, 32, 45, 32, 1, 1);
        CHECK(std::abs(g.sample(40, 32)[0]) < 1e-3);
        LiquifyBrush th = fr;
        th.tool = LiquifyTool::Thaw;
        g.strokeBegin(th, 40, 32, 1);
        CHECK(g.freezeAt(40, 32) < 0.01f);
        g.freezeAll();
        CHECK(g.freezeAt(5, 5) == 1.0f);
        g.invertFreeze();
        CHECK(g.freezeAt(5, 5) == 0.0f);
    }

    // Tourbillon, contraction, dilatation : déplacent autour du centre
    for (const LiquifyTool tool : {LiquifyTool::TwirlCw, LiquifyTool::Pucker, LiquifyTool::Bloat}) {
        LiquifyBrush b;
        b.tool = tool;
        b.size = 40;
        LiquifyField g(bounds, 2);
        g.strokeBegin(b, 48, 32, 1);
        for (int k = 0; k < 10; ++k) g.strokeSegment(b, 48, 32, 48, 32, 1, 1);
        CHECK(g.maxDisplacement() > 0.5f);
        const auto e = g.sample(58, 32);
        if (tool == LiquifyTool::Pucker) CHECK(e[0] > 0.2);  // lit plus loin du centre : le contenu se resserre
        if (tool == LiquifyTool::Bloat) CHECK(e[0] < -0.2);  // lit plus près : le contenu grossit
        if (tool == LiquifyTool::TwirlCw) CHECK(std::abs(e[1]) > 0.2);
    }

    // Options du masque : remplacer par une source, ajouter, soustraire, intersection, inverser
    {
        LiquifyField g(bounds, 2);
        const auto left = [](double x, double) { return x < 48 ? 1.0f : 0.0f; };
        const auto top = [](double, double y) { return y < 32 ? 1.0f : 0.0f; };
        g.combineFreeze(left, 0);
        CHECK(g.freezeAt(10, 50) == 1.0f && g.freezeAt(80, 50) == 0.0f);
        g.combineFreeze(top, 1);
        CHECK(g.freezeAt(80, 10) == 1.0f && g.freezeAt(80, 50) == 0.0f);
        g.combineFreeze(top, 2);
        CHECK(g.freezeAt(10, 10) == 0.0f && g.freezeAt(10, 50) == 1.0f);
        g.combineFreeze(left, 3);
        CHECK(g.freezeAt(10, 50) == 1.0f && g.freezeAt(80, 50) == 0.0f);
        g.combineFreeze(left, 4);
        CHECK(g.freezeAt(10, 50) == 0.0f && g.freezeAt(80, 50) == 1.0f);
    }

    // Bords verrouillés : un trait qui tire depuis le bord répète le bord ; sinon le vide entre
    {
        LiquifyBrush b;
        b.size = 40;
        LiquifyField g(bounds, 2);
        g.strokeBegin(b, 2, 32, 1);
        g.strokeSegment(b, 2, 32, 22, 32, 1, 1);
        Plane pinned;
        pinned.pixels.fillRect(bounds, {255, 0, 0, 255});
        Plane open = pinned;
        applyLiquify(pinned, g, true);
        applyLiquify(open, g, false);
        CHECK(pinned.pixelAt(4, 32).a == 255);
        CHECK(open.pixelAt(4, 32).a < 200);
    }

    // Le filtre dosé par la sélection : hors sélection, rien ne bouge
    {
        LiquifyField g(bounds, 2);
        g.strokeBegin(warp, 40, 32, 1);
        g.strokeSegment(warp, 40, 32, 52, 32, 1, 1);
        Plane a = plane;
        const Mask sel = Mask::rect(96, 64, {0, 0, 44, 64});
        CHECK(!liquifyLayer(a, sel, g, true).empty());
        CHECK(a.pixelAt(41, 32).r < 255); // dans la sélection, la colonne blanche est partie vers la droite
        int movedOutside = 0;
        for (int x = 44; x < 70; ++x) movedOutside += a.pixelAt(x, 32).r;
        CHECK(movedOutside == 0);
    }

    // Décalage à gauche et, avec Alt, à droite : déplacements opposés, perpendiculaires au trait
    {
        LiquifyBrush b;
        b.size = 40;
        b.tool = LiquifyTool::PushLeft;
        LiquifyField left(bounds, 2), right(bounds, 2);
        left.strokeBegin(b, 40, 32, 1);
        left.strokeSegment(b, 40, 32, 56, 32, 1, 1);
        b.tool = LiquifyTool::PushRight;
        right.strokeBegin(b, 40, 32, 1);
        right.strokeSegment(b, 40, 32, 56, 32, 1, 1);
        const auto l = left.sample(50, 32), r = right.sample(50, 32);
        CHECK(std::abs(l[1]) > 1 && std::abs(l[0]) < 0.5);
        CHECK(l[1] * r[1] < 0 && std::abs(std::abs(l[1]) - std::abs(r[1])) < 0.2 * std::abs(l[1])); // la composition n'est pas linéaire
        // Nœuds remplacés (maillage chargé) : seulement à la bonne taille
        LiquifyField g(bounds, 2);
        g.setNodes(left.displacement(), left.freeze());
        CHECK(std::abs(g.sample(50, 32)[1] - l[1]) < 1e-6);
        g.setNodes({}, {});
        CHECK(!g.identity());
    }

    // Un champ immense devient plus grossier au lieu de demander des gigaoctets
    const LiquifyField huge(Rect{0, 0, 300000, 300000}, 2);
    CHECK(huge.cell() > 64);
    CHECK(LiquifyField::autoCell(bounds) == 2 && LiquifyField::autoCell({0, 0, 4000, 3000}) == 4);
}

static void testSampledTip()
{
    // Pointe en L de 10 × 10 dans une carte de 20 × 20 : recadrée sur la partie peinte
    std::vector<float> amount(400, 0.0f);
    for (int y = 5; y < 15; ++y) amount[static_cast<size_t>(y) * 20 + 5] = 1; // trait vertical
    for (int x = 5; x < 15; ++x) amount[14 * 20 + static_cast<size_t>(x)] = 1; // trait horizontal en bas
    const auto tip = makeBrushTip(amount, 20, 20);
    CHECK(tip && tip->width == 10 && tip->height == 10);
    CHECK(!makeBrushTip(std::vector<float>(16, 0.0f), 4, 4)); // rien de peint
    // Taille et dureté en glissant (PhotoCraft #11891, #17569, #17614) : 50 points vers le bas donnent 13 %, 150 donnent 38 %
    {
        BrushResize r(20, 0, false);
        r.move(0, 50, 1);
        CHECK(std::abs(r.level() - 0.13) < 1e-9 && r.diameter() == 20 && r.levelMoved());
        r.move(0, 150, 1);
        CHECK(std::abs(r.level() - 0.38) < 1e-9);
        r.move(30, 0, 2); // zoom 200 % : 15 pixels du document
        CHECK(r.diameter() == 50 && r.level() == 0 && !r.levelMoved());
        r.move(-500, 0, 1);
        CHECK(r.diameter() == 1);
        BrushResize b(20, 0.5, true); // Pinceau : un mouvement en biais ne change rien, la dureté est bornée en route
        b.move(10, 8, 1);
        CHECK(b.diameter() == 20 && b.level() == 0.5);
        b.move(20, 8, 1);
        CHECK(b.diameter() == 40 && b.level() == 0.5);
        b.move(20, 1008, 1);
        b.move(20, 968, 1);
        CHECK(b.diameter() == 40 && std::abs(b.level() - 0.9) < 1e-9);
    }
    // Gris d'une forme définie (PhotoCraft, define_brush_working_gray_tests.rs : 106, 108 et 51 à 2 niveaux près)
    CHECK(std::abs(workingGray({128 / 255.0f, 128 / 255.0f, 128 / 255.0f}) * 255 - 106) <= 2);
    CHECK(std::abs(workingGray({1, 0, 0}) * 255 - 108) <= 2);
    CHECK(std::abs(workingGray({0, 0, 1}) * 255 - 51) <= 2);
    CHECK(workingGray({1, 1, 1}) > 0.9999f && workingGray({0, 0, 0}) == 0);
    // Tampon de 20 px : la pointe agrandie deux fois ; le coin bas gauche peint, le haut droit non
    Plane layer;
    BrushSettings b;
    b.tip = tip;
    b.size = 20;
    b.pressureSize = false;
    BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 60, 60});
    stroke.begin(30, 30, 1);
    CHECK(layer.pixels.pixel(21, 38).a > 200 && layer.pixels.pixel(38, 21).a == 0 && layer.pixels.pixel(30, 30).a == 0);
    // Retourner X : le L passe à droite
    Plane flipped;
    b.flipX = true;
    BrushStroke fs(flipped, b, {0, 0, 0, 255}, false, {0, 0, 60, 60});
    fs.begin(30, 30, 1);
    CHECK(flipped.pixels.pixel(38, 38).a > 200 && flipped.pixels.pixel(21, 21).a == 0);
}

static void testSymmetry()
{
    // Valeurs de PhotoCraft : point (12, 25), centre (20, 30)
    const auto first = [](SymmetryMode mode) {
        Symmetry s;
        s.mode = mode;
        s.cx = 20;
        s.cy = 30;
        s.axes = Symmetry::defaultAxes(mode);
        return s;
    };
    const auto near2 = [](std::array<double, 2> p, double x, double y) { return std::abs(p[0] - x) < 1e-9 && std::abs(p[1] - y) < 1e-9; };
    CHECK(near2(first(SymmetryMode::Vertical).mirrors()[0].map(12, 25), 28, 25));
    CHECK(near2(first(SymmetryMode::Horizontal).mirrors()[0].map(12, 25), 12, 35));
    CHECK(near2(first(SymmetryMode::Diagonal).mirrors()[0].map(12, 25), 15, 22));
    const auto dual = first(SymmetryMode::Dual).mirrors();
    CHECK(dual.size() == 3 && near2(dual[0].map(12, 25), 28, 25) && near2(dual[1].map(12, 25), 12, 35) && near2(dual[2].map(12, 25), 28, 35));
    // Radial : 5 segments par défaut (2 à 12), 4 copies tournées ; mandala : 3 axes (3 à 10), 2 × 3 - 1 copies
    CHECK(Symmetry::defaultAxes(SymmetryMode::Radial) == 5 && Symmetry::axesRange(SymmetryMode::Radial)[1] == 12);
    CHECK(first(SymmetryMode::Radial).mirrors().size() == 4 && first(SymmetryMode::Mandala).mirrors().size() == 5);
    for (const Mirror& m : first(SymmetryMode::Radial).mirrors()) CHECK(!m.reflects());
    // Le diagonal suit la diagonale du document
    const Symmetry diag = Symmetry::forDocument(SymmetryMode::Diagonal, 200, 100);
    CHECK(diag.cx == 100 && diag.cy == 50);
    const auto seg = diag.segments(200, 100);
    CHECK(seg.size() == 1 && std::abs(std::abs(seg[0][2] - seg[0][0]) - 200) < 1e-6 && std::abs(std::abs(seg[0][3] - seg[0][1]) - 100) < 1e-6);
    // Le pinceau : un tampon à gauche de l'axe vertical est copié à droite
    Plane layer;
    BrushSettings b;
    b.size = 6;
    b.hardness = 1;
    BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 100, 100});
    stroke.setMirrors(Symmetry::forDocument(SymmetryMode::Vertical, 100, 100).mirrors());
    stroke.begin(20.5f, 40.5f, 1);
    CHECK(layer.pixels.pixel(20, 40).a == 255 && layer.pixels.pixel(79, 40).a == 255 && layer.pixels.pixel(50, 40).a == 0);
}

static void testBrushPresets()
{
    const auto& presets = builtinBrushPresets();
    CHECK(presets.size() == 13 && presets[0].name == "Rond flou" && presets[1].name == "Rond dur");
    CHECK(presets[0].brush.size == 45 && presets[0].brush.hardness == 0 && presets[1].brush.hardness == 1);
    CHECK(presets[2].brush.shapeDynamics.enabled && presets[2].brush.shapeDynamics.size.control == BrushControl::PenPressure);
    CHECK(presets[7].brush.transfer.flow.minimum == 0.2f && presets[7].brush.hardness == 0.9f);
    for (const auto& p : presets) CHECK(p.group == "Formes générales");
    // Choisir Rond dur : la taille de l'outil reste (forme ronde sans taille), son mode, opacité et flux aussi
    BrushSettings current;
    current.size = 77;
    current.opacity = 0.5f;
    current.flow = 0.4f;
    current.mode = BlendMode::Multiply;
    current.smoothing.amount = 0.3f;
    current.pressureOpacity = true; // les boutons de pression de la barre restent (PhotoCraft, keep_tool_settings)
    current.pressureSize = true;
    BrushSettings b = pickPreset(presets[1], current);
    CHECK(b.pressureOpacity && b.pressureSize);
    CHECK(b.size == 77 && b.hardness == 1 && b.spacing == 0.05f && b.opacity == 0.5f && b.flow == 0.4f && b.mode == BlendMode::Multiply);
    CHECK(b.smoothing.amount == 0.3f);
    // Calligraphie plate : sa taille, son angle et son arrondi
    const auto flat = std::find_if(presets.begin(), presets.end(), [](const BrushPreset& p) { return p.name == "Calligraphie plate"; });
    CHECK(flat != presets.end());
    b = pickPreset(*flat, current);
    CHECK(b.size == 28 && b.angle == 45 && b.roundness == 0.2f);
}

static void testSmoothing()
{
    // Un glisser rapide de x = 100 à 300 en 40 pas (règles et mesures de PhotoCraft)
    const auto drag = [](const SmoothingSettings& cfg) {
        Smoother sm(cfg, 1.0);
        std::vector<SmoothPoint> out;
        for (int i = 0; i <= 40; ++i) sm.push({100.0 + i * 5.0, 100, 1, 0}, out);
        sm.finish(out);
        return out;
    };
    SmoothingSettings s;
    CHECK(s.amount == 0.1f && !s.pulledString && s.catchUp && !s.catchUpOnEnd && s.adjustForZoom);
    s.amount = 0.5f;
    CHECK(drag(s).back().x < 299);
    s.catchUpOnEnd = true;
    CHECK(drag(s).back().x == 300 && drag(s).back().y == 100);
    // Sans lissage : les points tels quels
    s.amount = 0;
    CHECK(drag(s).size() == 41);
    // Case Lissage décochée : le taux reste, le lissage est coupé
    s.amount = 0.5f;
    s.enabled = false;
    CHECK(drag(s).back().x == 300 && drag(s).size() == 41);
    s.enabled = true;
    // Corde tendue à 50 % : 150 px ; avec « Ajuster pour le zoom » à 200 %, 75 px du document
    CHECK(std::abs(Smoother::stringLength({.amount = 0.5f, .pulledString = true}, 1.0) - 150) < 1e-9);
    CHECK(std::abs(Smoother::stringLength({.amount = 0.5f, .pulledString = true}, 2.0) - 75) < 1e-9);
    s = {.amount = 0.5f, .pulledString = true, .catchUpOnEnd = true};
    const auto pulled = drag(s);
    CHECK(!pulled.empty() && std::abs(pulled.back().x - 150) < 1e-6); // reste à la longueur de la corde, même avec le rattrapage
    // Avec horodatage (stylet, un point toutes les 10 ms) : 10 % puis 50 %, 19 px et 78 px de retard, à un quart près
    // (mesures de PhotoCraft, smoothing_lag_tests.rs)
    const auto timed = [](float amount) {
        Smoother sm({.amount = amount}, 1.0);
        std::vector<SmoothPoint> out;
        for (int i = 0; i <= 40; ++i) sm.push({100.0 + i * 5.0, 100, 1, i * 10.0, true}, out);
        return 300 - out.back().x;
    };
    CHECK(std::abs(timed(0.1f) - 19) <= 19 * 0.25 && std::abs(timed(0.5f) - 78) <= 78 * 0.25);
    // Le pointeur arrêté : le pinceau rattrape avec le temps
    Smoother sm({.amount = 0.5f}, 1.0);
    std::vector<SmoothPoint> out;
    sm.push({0, 0, 1, 0}, out);
    sm.push({100, 0, 1, 10}, out);
    CHECK(sm.lagging());
    for (int i = 2; i < 1000; ++i) sm.push({100, 0, 1, i * 10.0}, out);
    CHECK(!sm.lagging() && out.back().x > 99.9);
}

// Lissage par point du pointeur et angles arrondis (PhotoCraft, smoothing_long_stroke_lag_tests.rs et brush_tests.rs)
static void testSmoothingPerSampleAndCorners()
{
    CHECK(Smoother::pullFor(0) == 1 && std::abs(Smoother::pullFor(0.5) - 0.066) < 1e-9 && Smoother::pullFor(1) == Smoother::pullFor(0.75));
    // Longs traits : 500 px par pas de 6 px, retard mesuré selon le temps entre deux points
    struct Case {
        float amount;
        double stepMs, lag;
    };
    for (const Case& c : {Case{0.10f, 8, 42}, Case{0.10f, 30, 25}, Case{0.25f, 8, 77}, Case{0.50f, 8, 169}, Case{0.50f, 30, 95}, Case{0.50f, 60, 51},
                          Case{0.75f, 8, 213}, Case{1.0f, 8, 213}, Case{1.0f, 30, 121}, Case{1.0f, 60, 60}}) {
        Smoother sm({.amount = c.amount}, 1.0);
        std::vector<SmoothPoint> out;
        for (int i = 0; i <= 84; ++i) {
            const double x = i == 84 ? 600.0 : 100.0 + i * 6.0;
            sm.push({x, 300, 1, (x - 100) * c.stepMs / 6}, out);
        }
        CHECK(std::abs(600 - out.back().x - c.lag) <= std::max(c.lag * 0.25, 4.0));
    }
    // Stylet : chaque point compte, aussi ceux du même instant ; souris : ils sont réunis
    const auto run = [](double ms, bool pen) {
        Smoother sm({.amount = 0.5f, .catchUp = false}, 1.0);
        std::vector<SmoothPoint> out;
        for (int i = 0; i <= 40; ++i) sm.push({i * 5.0, 0, 1, i * ms, pen}, out);
        return out.back().x;
    };
    CHECK(std::abs(run(4, true) - run(32, true)) < 1e-9 && std::abs(run(16, false) - run(32, true)) < 1e-9 && run(4, false) < run(16, false) - 1);

    // Un cercle rapide de 12 points : sans lissage un polygone (virages de 30°), avec la case Lissage une courbe, au
    // plus 8° entre deux pas de 2 px ; elle passe par chaque point
    const auto path = [](const SmoothingSettings& cfg, const std::vector<SmoothPoint>& pts) {
        StrokeSmoother s(cfg, 1.0);
        std::vector<SmoothPoint> out;
        for (const SmoothPoint& p : pts) s.push(p, out);
        s.finish(out);
        return out;
    };
    const auto sharpest = [](const std::vector<SmoothPoint>& o) {
        double worst = 0;
        for (size_t i = 2; i < o.size(); ++i) {
            const double a = std::atan2(o[i - 1].y - o[i - 2].y, o[i - 1].x - o[i - 2].x), b = std::atan2(o[i].y - o[i - 1].y, o[i].x - o[i - 1].x);
            worst = std::max(worst, std::abs(std::remainder(b - a, 2 * std::numbers::pi)) * 180 / std::numbers::pi);
        }
        return worst;
    };
    std::vector<SmoothPoint> circle;
    for (int i = 0; i <= 12; ++i) circle.push_back({100 + 60 * std::cos(i * std::numbers::pi / 6), 100 + 60 * std::sin(i * std::numbers::pi / 6), 1, i * 16.0});
    CHECK(sharpest(path({.enabled = false, .amount = 0}, circle)) > 29);
    const auto round = path({.amount = 0}, circle);
    CHECK(round.size() > 100 && sharpest(round) < 8);
    for (const SmoothPoint& p : circle)
        CHECK(std::any_of(round.begin(), round.end(), [&](const SmoothPoint& q) { return std::hypot(q.x - p.x, q.y - p.y) < 1e-9; }));
    for (const SmoothPoint& q : round) CHECK(std::abs(std::hypot(q.x - 100, q.y - 100) - 60) < 2);
    // Tout droit : les points tels quels
    std::vector<SmoothPoint> line;
    for (int i = 0; i < 10; ++i) line.push_back({i * 20.0, 50, 1, i * 8.0});
    CHECK(path({.amount = 0}, line).size() == 10);
    // Au-dessus de 0 %, un zigzag garde ses angles
    std::vector<SmoothPoint> zigzag;
    for (int i = 0; i < 8; ++i) zigzag.push_back({i * 20.0, i % 2 ? 40.0 : 0.0, 1, i * 16.0, true});
    CHECK(sharpest(path({.amount = 0.1f}, zigzag)) > 20);
    // Le dernier arc attend le point suivant ; un point répété (pointeur arrêté) ou la fin du trait le trace
    StrokeSmoother s({.amount = 0}, 1.0);
    std::vector<SmoothPoint> out;
    s.push({0, 0, 1, 0}, out);
    s.push({50, 0, 1, 16}, out);
    s.push({50, 50, 1, 32}, out);
    CHECK(s.waiting() && out.back().x == 50 && out.back().y == 0);
    s.push({50, 50, 1, 80}, out);
    CHECK(!s.waiting() && out.back().y == 50);
}

// Tracé de pixels peints d'un clic du Crayon en (99,4 ; 99,4), lignes séparées par « / » (masques de PhotoCraft)
static std::string pencilMask(float size, float angle, float roundness)
{
    Plane layer;
    BrushSettings b;
    b.aliased = true;
    b.hardness = 1;
    b.pressureSize = false;
    b.size = size;
    b.angle = angle;
    b.roundness = roundness;
    BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 200, 200});
    stroke.begin(99.4f, 99.4f, 1);
    int x0 = 200, y0 = 200, x1 = -1, y1 = -1;
    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 200; ++x)
            if (layer.pixels.pixel(x, y).a) x0 = std::min(x0, x), x1 = std::max(x1, x), y0 = std::min(y0, y), y1 = std::max(y1, y);
    std::string out;
    for (int y = y0; y <= y1; ++y) {
        if (y > y0) out += '/';
        for (int x = x0; x <= x1; ++x) out += layer.pixels.pixel(x, y).a ? '#' : '.';
    }
    return out;
}

// Dégradé : échantillon et tramage ; Fondu par pixels entiers (gradient_dissolve_tests.rs) ; région du pot
static void testGradientToolRules()
{
    const auto draw = [](float opacity, bool fill, Rgba8 to) {
        Plane p;
        p.pixels.fillRect({0, 0, 64, 64}, {255, 255, 255, 255});
        GradientOptions g;
        g.from = {0, 0, 0, 255};
        g.to = to;
        g.dither = false;
        g.fill.mode = BlendMode::Dissolve;
        g.fill.opacity = opacity;
        if (fill) fillColor(p, {0, 0, 64, 64}, {0, 0, 0, 255}, {}, g.fill);
        else fillGradient(p, {0, 0, 64, 64}, {0, 32}, {64, 32}, g, {});
        std::vector<uint8_t> out;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) {
                const uint8_t v = p.pixels.pixel(x, y).r;
                CHECK(v == 0 || v == 255);
                out.push_back(v == 0);
            }
        return out;
    };
    const auto share = [](const std::vector<uint8_t>& v) { return static_cast<double>(std::count(v.begin(), v.end(), 1)) / static_cast<double>(v.size()); };
    const Rgba8 black{0, 0, 0, 255};
    for (const float o : {0.25f, 0.5f, 0.75f}) CHECK(std::abs(share(draw(o, false, black)) - o) < 0.03);
    CHECK(draw(0.504f, false, black) == draw(0.506f, false, black) && draw(0.5f, false, black) != draw(0.51f, false, black)); // niveaux
    CHECK(draw(0.5f, false, black) == draw(0.5f, true, black) && share(draw(1, false, black)) == 1);
    const auto low = draw(0.25f, false, black), high = draw(0.5f, false, black);
    for (size_t i = 0; i < low.size(); ++i) CHECK(low[i] <= high[i]);
    const auto fade = draw(1, false, {0, 0, 0, 0});
    CHECK(share(fade) > 0.4 && share(fade) < 0.6);
    // Lu un pixel en haut à gauche du centre : le pixel 10 d'un tracé de 100 px vaut 9,5 %
    Plane ramp;
    GradientOptions g;
    g.from = black;
    g.to = {255, 255, 255, 255};
    g.dither = false;
    fillGradient(ramp, {0, 0, 101, 1}, {0, 0}, {100, 0}, g, {});
    CHECK(ramp.pixels.pixel(10, 0).r == 24 && ramp.pixels.pixel(0, 0).r == 0);
    // Angulaire (PhotoCraft #13061) : tracé de (400, 300) vers (200, 300) ; la rangée 301 de la couture garde la
    // couleur de départ, la couleur de fin commence à la rangée 302 ; où le pointeur était dans le pixel ne compte pas
    g.type = GradientType::Angle;
    const auto angle = [&](PointF p0, PointF p1) {
        Plane a;
        fillGradient(a, {0, 0, 800, 600}, p0, p1, g, {});
        return a;
    };
    const Plane whole = angle({400, 300}, {200, 300}), inside = angle({400.7f, 300.2f}, {200.1f, 300.9f});
    const auto r = [](const Plane& a, int x, int y) { return static_cast<int>(a.pixels.pixel(x, y).r); };
    for (const auto& [x, end] : {std::pair{10, 255}, std::pair{150, 255}, std::pair{250, 255}, std::pair{350, 254}}) {
        CHECK(r(whole, x, 300) <= 1 && r(whole, x, 301) <= 1 && std::abs(r(whole, x, 302) - end) <= 1 && std::abs(r(whole, x, 303) - end) <= 1);
        for (int y = 298; y <= 304; ++y) CHECK(r(inside, x, y) == r(whole, x, y));
    }
    CHECK(r(whole, 399, 301) <= 1 && std::abs(r(whole, 399, 302) - 236) <= 2);
    // Couture en biais : (461, 381) lu en (460,5 ; 380,5), juste sur le rayon de départ
    const Plane slant = angle({400, 300}, {403, 304});
    CHECK(r(slant, 461, 381) <= 1 && r(slant, 461, 382) <= 1 && r(slant, 461, 380) >= 253);
}

static // Touches [ et ], Maj + [ et Maj + ] : suites de PhotoCraft
void testBrushKeySteps()
{
    struct Row {
        float size, smaller, larger;
    };
    for (const Row& r : {Row{1.25f, 1, 2}, Row{2.4f, 1, 3}, Row{2.5f, 2, 4}, Row{0.5f, 1, 2}, Row{10, 9, 15}, Row{12, 10, 15}, Row{49.5f, 45, 60}, Row{100.5f, 100, 125},
                         Row{176, 175, 200}, Row{301, 300, 400}, Row{1501, 1500, 1600}, Row{4999, 4900, 5000}, Row{5000, 4900, 5000}, Row{1, 1, 2}}) {
        CHECK(img::brushSizeStep(r.size, false) == r.smaller);
        CHECK(img::brushSizeStep(r.size, true) == r.larger);
    }
    CHECK(img::brushHardnessStep(0.37f, true) == 0.5f && img::brushHardnessStep(0.37f, false) == 0.25f);
    CHECK(img::brushHardnessStep(0.5f, true) == 0.75f && img::brushHardnessStep(1, true) == 1 && img::brushHardnessStep(0, false) == 0);
    // Maj + clic du Pinceau de sélection : la ligne couvre le point visé (pas de 20 px, 30 px de long)
    const img::Mask line = img::selectionBrushStroke({}, 800, 600, {{200, 300}, {230, 300}}, 200, 1, 1, false);
    CHECK(line.at(327, 300) == 255 && line.at(332, 300) == 0);
}

// Ellipse nette : bord d'un pixel le long des deux axes (elliptic_tip_hard_edge_tests.rs, PhotoCraft #18101)
static void testHardEllipseTip()
{
    const auto alpha = [](float c) { return static_cast<int>(std::lround((1 - c) * 255)); };
    const auto erased = [&](float angleDeg, float roundness, int& w, int& h) {
        const RoundTip tip(200, 40, 20, 1, angleDeg * 3.14159265f / 180, roundness);
        const Rect b = tip.box();
        int x0 = 1 << 30, y0 = 1 << 30, x1 = -(1 << 30), y1 = -(1 << 30), count = 0;
        for (int y = b.y; y < b.y + b.h; ++y)
            for (int x = b.x; x < b.x + b.w; ++x)
                if (alpha(tip.at(x, y)) < 10) {
                    x0 = std::min(x0, x), y0 = std::min(y0, y), x1 = std::max(x1, x + 1), y1 = std::max(y1, y + 1);
                    ++count;
                }
        w = x1 - x0, h = y1 - y0;
        return count;
    };
    // Tailles et nombres de pixels effacés mesurés
    for (const auto& [angle, ew, eh, measured] : {std::tuple{0.0f, 39, 11, 345}, {45.0f, 29, 29, 355}, {90.0f, 11, 39, 345}, {-30.0f, 33, 21, 349}}) {
        int w = 0, h = 0;
        const int count = erased(angle, 0.3f, w, h);
        CHECK(std::abs(w - ew) <= 1 && std::abs(h - eh) <= 1);
        CHECK(std::abs(count - measured) <= 30);
    }
    // Au plus un pixel partiel au bout de chaque demi-axe
    const RoundTip flat(200, 40, 20, 1, 0, 0.3f);
    const Rect b = flat.box();
    const auto partial = [&](int x0, int x1, int y0, int y1) {
        int n = 0;
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) n += alpha(flat.at(x, y)) >= 10 && alpha(flat.at(x, y)) <= 249;
        return n;
    };
    CHECK(partial(b.x, 200, 40, 41) <= 1 && partial(200, b.x + b.w, 40, 41) <= 1);
    CHECK(partial(200, 201, b.y, 40) <= 1 && partial(200, 201, 40, b.y + b.h) <= 1);
    // Sens de rotation : 45° monte vers la droite, -30° abaisse le bout droit
    const RoundTip r45(200, 40, 20, 1, 3.14159265f / 4, 0.3f), r30(200, 40, 20, 1, -3.14159265f / 6, 0.3f);
    CHECK(alpha(r45.at(210, 30)) < 10 && alpha(r45.at(188, 50)) < 10 && alpha(r45.at(210, 50)) == 255 && alpha(r45.at(188, 30)) == 255);
    CHECK(alpha(r30.at(212, 46)) < 10 && alpha(r30.at(212, 33)) == 255);
    // La pointe ronde garde son épaule plus large
    int w = 0, h = 0;
    erased(0, 1, w, h);
    CHECK(std::abs(w - 38) <= 1 && std::abs(h - 38) <= 1);
    const RoundTip round(200, 40, 20, 1);
    int ramp = 0;
    for (int x = 200; x < round.box().x + round.box().w; ++x) ramp += alpha(round.at(x, 40)) >= 10 && alpha(round.at(x, 40)) <= 249;
    CHECK(ramp >= 2);
}

void testPencilTips()
{
    // Pointes fines tournées mesurées : le petit axe garde 3 pixels (pencil_thin_tip_mask_tests.rs)
    CHECK(pencilMask(4, 30, 0.25f) == "..#./####/####/.#..");
    CHECK(pencilMask(5, 30, 0.25f) == ".####/#####/####.");
    CHECK(pencilMask(6, 30, 0.25f) == "...###/.#####/#####./###...");
    CHECK(pencilMask(7, 30, 0.25f) == "....##./..#####/.#####./#####../.##....");
    CHECK(pencilMask(9, 30, 0.25f) == "....###/..#####/.#####./#####../###....");
    CHECK(pencilMask(5, 45, 0.5f) == "...#./.####/.###./####./.#...");
    // Les autres gardent l'ellipse simple
    CHECK(pencilMask(4, 0, 0.5f) == "####/####" && pencilMask(5, 0, 0.5f) == ".###./#####/.###." && pencilMask(8, 0, 0.5f) == ".######./########/########/.######.");
    CHECK(pencilMask(6, 45, 0.5f) == ".###/####/####/###." && pencilMask(7, 45, 0.5f) == "..###/.####/#####/####./###..");
    CHECK(pencilMask(8, 30, 0.25f) == "....##/..###./.###../##...." && pencilMask(4, 30, 0.1f) == ".#/#." && pencilMask(5, 60, 0.25f) == "..#/.##/.#./##./#..");
    // Pression légère : une largeur minimale (pencil_pressure_min_width_tests.rs)
    const auto width = [](float size, float pressure) {
        Plane layer;
        BrushSettings b;
        b.aliased = true;
        b.hardness = 1;
        b.size = size;
        b.spacing = 0.25f;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 400, 200});
        stroke.begin(100, 100, pressure);
        stroke.lineTo(300, 100, pressure);
        int n = 0;
        for (int y = 0; y < 200; ++y) n += layer.pixels.pixel(200, y).a == 255;
        return n;
    };
    CHECK(width(41, 0.01f) == 3 && std::abs(width(41, 0.05f) - 4) <= 1 && std::abs(width(101, 0.02f) - 4) <= 1);
    CHECK(width(3, 0.01f) == 2 && width(3, 0.5f) == 2 && width(1, 0) == 1 && width(1, 1) == 1 && width(41, 0.5f) == width(21, 1));
    // Crayon d'un pixel : un escalier sans angle doublé, le même dans les deux sens, et sans trou aux virages
    const auto line = [](std::vector<PointF> pts) {
        Plane layer;
        BrushSettings b;
        b.aliased = true;
        b.hardness = 1;
        b.size = 1;
        b.pressureSize = false;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 100, 100});
        stroke.begin(static_cast<float>(pts[0].x), static_cast<float>(pts[0].y), 1);
        for (size_t i = 1; i < pts.size(); ++i) stroke.lineTo(static_cast<float>(pts[i].x), static_cast<float>(pts[i].y), 1);
        int n = 0;
        for (int y = 0; y < 100; ++y)
            for (int x = 0; x < 100; ++x) n += layer.pixels.pixel(x, y).a == 255;
        return n;
    };
    CHECK(line({{10.5, 10.5}, {50.5, 30.5}}) == 41);
    CHECK(line({{50.5, 30.5}, {10.5, 10.5}}) == 41);
    CHECK(line({{10.5, 10.5}, {20.5, 15.5}, {50.5, 30.5}}) == 41);
}

// Petits tampons sous une pression légère, profil de la pointe et tramage (PhotoCraft : eraser_light_pressure_tests.rs,
// history_brush_light_pressure_tests.rs, brush_tests.rs)
static void putPixel(Plane& layer, int x, int y, Rgba8 c)
{
    const uint8_t raw[4] = {c.r, c.g, c.b, c.a};
    layer.pixels.writeRect({x, y, 1, 1}, raw, 4);
}

static void testSmallDabsAndDither()
{
    const auto rows = [](float size, float pressure, int kind) {
        Plane layer;
        for (int y = 0; y < 200; ++y)
            for (int x = 100; x < 300; ++x) putPixel(layer, x, y, {0, 0, 0, 255});
        BrushSettings b;
        b.size = size;
        b.hardness = 1;
        b.spacing = 0.25f;
        b.smoothing.amount = 0;
        BrushStroke stroke(layer, b, {255, 255, 255, 255}, kind == 1, {0, 0, 400, 200});
        if (kind == 2) stroke.setSource([](int, int) { return Rgba8{255, 255, 255, 255}; }, true);
        stroke.begin(100, 100, pressure);
        stroke.lineTo(200, 100, pressure);
        stroke.lineTo(300, 100, pressure);
        std::vector<int> out;
        for (int y = 0; y < 200; ++y) {
            const Rgba8 p = layer.pixels.pixel(200, y);
            if (kind == 1 ? p.a < 255 : p.r > 0) out.push_back(kind == 1 ? p.a : p.r);
        }
        return out;
    };
    const auto all = [](const std::vector<int>& v, auto f) { return !v.empty() && std::all_of(v.begin(), v.end(), f); };
    CHECK(all(rows(13, 0.01f, 1), [](int a) { return a >= 235; }) && all(rows(41, 0.01f, 1), [](int a) { return a >= 225; }));
    const std::vector<int> e = rows(13, 0.1f, 1);
    CHECK(e.size() >= 2 && e.size() <= 3 && *std::min_element(e.begin(), e.end()) >= 65 && *std::min_element(e.begin(), e.end()) <= 100);
    const std::vector<int> h = rows(41, 0.01f, 2), h13 = rows(13, 0.1f, 2);
    CHECK(h.size() <= 2 && all(h, [](int r) { return r <= 30; }));
    CHECK(h13.size() >= 2 && h13.size() <= 3 && *std::max_element(h13.begin(), h13.end()) >= 33 && *std::max_element(h13.begin(), h13.end()) <= 194);
    CHECK(rows(41, 0.5f, 1).size() >= 23 && rows(41, 0.5f, 1).size() <= 25);
    // Pointe douce : une gaussienne (8 % à 1,05 rayon) ; pointe nette : un disque au bord d'un pixel
    const TipProfile soft(100, 0), hard(100, 1);
    CHECK(std::abs(soft.falloff(105) - 0.08f) < 0.01f && hard.falloff(98) == 1 && hard.falloff(102) < 0.01f);
    // Tramage : un trait faible et doux dépose en moyenne sa vraie valeur, et chaque trait arrondit autrement
    const auto paint = [](uint64_t seed) {
        Plane layer;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) putPixel(layer, x, y, {0, 0, 0, 255});
        BrushSettings b;
        b.size = 400;
        b.hardness = 1;
        b.opacity = 0.01f; // 2,55 niveaux de blanc
        b.pressureSize = false;
        b.seed = seed;
        BrushStroke stroke(layer, b, {255, 255, 255, 255}, false, {0, 0, 64, 64});
        stroke.begin(32, 32, 1);
        return layer;
    };
    const Plane p1 = paint(1), p2 = paint(2);
    double sum = 0;
    int differ = 0;
    for (int y = 0; y < 64; ++y)
        for (int x = 0; x < 64; ++x) {
            const Rgba8 a = p1.pixels.pixel(x, y);
            CHECK(a.a == 255 && (a.r == 2 || a.r == 3));
            sum += a.r;
            differ += a.r != p2.pixels.pixel(x, y).r;
        }
    CHECK(std::abs(sum / 4096 - 2.55) < 0.05 && differ > 1000);
    // Pavé : un dernier carré sous le pointeur quand l'espacement s'arrête avant
    Plane block;
    BrushSettings b;
    b.square = true;
    b.size = 16;
    b.spacing = 1;
    b.pressureSize = false;
    BrushStroke stroke(block, b, {0, 0, 0, 255}, false, {0, 0, 200, 60});
    stroke.begin(20, 30, 1);
    stroke.lineTo(60, 30, 1);
    CHECK(block.pixels.pixel(66, 30).a == 0);
    stroke.finish();
    CHECK(block.pixels.pixel(66, 30).a == 255 && stroke.finish().empty());
}

// Gomme d'arrière-plan et Densité − (PhotoCraft : bg_erase_semi_transparent_hotspot_tests.rs,
// bg_erase_tolerance_pressure_tests.rs, bg_eraser_spacing_half_tip_tests.rs, dodge_airbrush_tests.rs)
static void testBackgroundEraserRules()
{
    const auto click = [](int around, int patch, float tolerance, ReplaceSampling sampling) {
        Plane layer;
        for (int y = 0; y < 200; ++y)
            for (int x = 0; x < 200; ++x) {
                const bool in = x >= 90 && x < 110 && y >= 90 && y < 110;
                const auto a = static_cast<uint8_t>(in ? patch : around);
                putPixel(layer, x, y, {a, 0, 0, a});
            }
        BrushSettings b;
        b.size = 60;
        b.hardness = 1;
        b.pressureSize = false;
        RetouchSettings r;
        r.kind = RetouchKind::BackgroundErase;
        r.tolerance = tolerance;
        r.sampling = sampling;
        RetouchStroke stroke(layer, b, r, {0, 0, 200, 200});
        stroke.begin(100, 100, 1);
        CHECK(layer.pixels.pixel(100, 100).a == 0);
        return static_cast<int>(layer.pixels.pixel(100, 120).a);
    };
    const auto near = [](int a, int b) { return std::abs(a - b) <= 2; };
    for (const ReplaceSampling s : {ReplaceSampling::Continuous, ReplaceSampling::Once}) {
        CHECK(near(click(255, 128, 0.5f, s), 0) && near(click(255, 102, 0.5f, s), 94) && near(click(255, 64, 0.5f, s), 253) && click(255, 26, 0.5f, s) == 255);
        CHECK(near(click(255, 26, 1, s), 201) && near(click(255, 64, 1, s), 123) && near(click(128, 26, 0.5f, s), 73) && near(click(26, 255, 0.5f, s), 0));
    }
    // Tolérance selon la pression : un stylet à 25 % vaut une tolérance de 25 %
    const auto strips = [](float tolerance, bool byPressure, float pressure) {
        Plane layer;
        for (int y = 0; y < 144; ++y)
            for (int x = 0; x < 64; ++x) putPixel(layer, x, y, {200, static_cast<uint8_t>(40 + 20 * (x / 8)), 40, 255});
        BrushSettings b;
        b.size = 101;
        b.hardness = 1;
        b.pressureSize = false;
        RetouchSettings r;
        r.kind = RetouchKind::BackgroundErase;
        r.sampling = ReplaceSampling::BackgroundSwatch;
        r.limits = ReplaceLimits::Discontiguous;
        r.swatch = {200, 40, 40, 255};
        r.tolerance = tolerance;
        r.pressureTolerance = byPressure;
        RetouchStroke stroke(layer, b, r, {0, 0, 64, 144});
        stroke.begin(32, 72, pressure);
        std::vector<int> out;
        for (int i = 0; i < 8; ++i) out.push_back(layer.pixels.pixel(i * 8 + 4, 72).a);
        return out;
    };
    const std::vector<int> quarter = strips(1, true, 0.25f);
    CHECK(quarter == strips(0.25f, false, 1) && quarter[0] == 0 && quarter[3] < 255 && quarter[4] == 255);
    CHECK(strips(1, true, 1) == strips(1, false, 1) && strips(1, false, 0.25f) == strips(1, false, 1));
    // Espacement : un trait de 20 px à 25 % pose un tampon tous les 10 px (festons), et rien sous un demi-pixel
    const auto drag = [](float size, float pressure, bool pressureSize) {
        Plane layer;
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 540; ++x) putPixel(layer, x, y, {255, 255, 255, 255});
        BrushSettings b;
        b.size = size;
        b.hardness = 1;
        b.spacing = 0.25f;
        b.pressureSize = pressureSize;
        RetouchSettings r;
        r.kind = RetouchKind::BackgroundErase;
        r.sampling = ReplaceSampling::Once;
        RetouchStroke stroke(layer, b, r, {0, 0, 540, 60});
        stroke.begin(100, 30, pressure);
        for (int i = 1; i <= 60; ++i) stroke.lineTo(100 + 400 * static_cast<float>(i) / 60, 30, pressure);
        return layer;
    };
    const Plane scallops = drag(20, 1, false);
    for (const int x : {130, 140, 150}) CHECK(scallops.pixels.pixel(x + 5, 38).a - scallops.pixels.pixel(x, 38).a > 38);
    const Plane light = drag(13, 0.01f, true);
    for (int x = 90; x < 510; ++x) CHECK(light.pixels.pixel(x, 29).a == 255 && light.pixels.pixel(x, 30).a == 255);
    // Densité − : l'aérographe dépasse l'effet d'un trait, pointeur immobile ; sans lui, le plafond reste
    const auto dodge = [](bool air) {
        Plane layer;
        for (int y = 0; y < 60; ++y)
            for (int x = 0; x < 60; ++x) putPixel(layer, x, y, {100, 100, 100, 255});
        BrushSettings b;
        b.size = 30;
        b.hardness = 1;
        b.pressureSize = false;
        b.buildUp = air;
        RetouchSettings r;
        r.kind = RetouchKind::Dodge;
        RetouchStroke stroke(layer, b, r, {0, 0, 60, 60});
        stroke.begin(30, 30, 1);
        const int first = layer.pixels.pixel(30, 30).r;
        stroke.advanceTime(1000);
        return std::pair{first, static_cast<int>(layer.pixels.pixel(30, 30).r)};
    };
    const auto off = dodge(false), on = dodge(true);
    CHECK(off.first == off.second && on.first == off.first && on.second > on.first + 60);
    // Pinceau mélangeur : « Nettoyer la forme » tient malgré le chargement automatique
    const std::array<float, 4> pink{1, 0.4f, 0.7f, 1}, green{0, 1, 0, 1};
    MixerState st;
    st.beginStroke(pink);
    st.endStroke(pink, true, true);
    st.cleanBrush();
    st.beginStroke(pink);
    st.endStroke(pink, true, true);
    CHECK(!st.reservoir);
    st.beginStroke(green);
    st.endStroke(green, true, true);
    CHECK(st.reservoir == green);
}

static void testBrushDynamics()
{
    {
        // Effacer les commandes de forme : les sections reviennent à leurs défauts, la pointe et le Lissage restent
        BrushSettings b;
        b.size = 40;
        b.shapeDynamics.enabled = true;
        b.scattering.enabled = true;
        b.colorDynamics.enabled = true;
        b.transfer.enabled = true;
        b.wetEdges = b.noise = b.buildUp = true;
        b.buildUpRate = 3;
        b.smoothing.amount = 0.5f;
        const BrushSettings c = clearBrushControls(b);
        CHECK(!c.shapeDynamics.enabled && !c.scattering.enabled && !c.colorDynamics.enabled && !c.transfer.enabled);
        CHECK(!c.wetEdges && !c.noise && !c.buildUp && c.buildUpRate == BrushSettings{}.buildUpRate);
        CHECK(c.size == 40 && c.smoothing.amount == 0.5f);
    }
    // Pointe elliptique : arrondi 25 %, angle 0 (axe long horizontal) ; puis 90° (axe long vertical)
    {
        Plane layer;
        BrushSettings b;
        b.size = 40;
        b.hardness = 1;
        b.roundness = 0.25f;
        BrushStroke stroke(layer, b, {255, 0, 0, 255}, false, {0, 0, 100, 100});
        stroke.begin(50, 50, 1);
        CHECK(layer.pixels.pixel(62, 50).a == 255 && layer.pixels.pixel(50, 57).a == 0 && layer.pixels.pixel(50, 52).a == 255);
        Plane turned;
        b.angle = 90;
        BrushStroke t(turned, b, {255, 0, 0, 255}, false, {0, 0, 100, 100});
        t.begin(50, 50, 1);
        CHECK(turned.pixels.pixel(50, 62).a == 255 && turned.pixels.pixel(57, 50).a == 0);
        // Le pas suit le petit axe : 40 × 25 % × 25 % = 2,5 px
        Plane spaced;
        b.angle = 0;
        b.spacing = 0.25f;
        BrushStroke sp(spaced, b, {255, 0, 0, 255}, false, {0, 0, 100, 100});
        CHECK(sp.dabsAt(0, 0, 1, 0).size() == 1);
    }
    // Hasard : même graine, même suite ; dans [0, 1)
    CHECK(brushRandom(7, 3, 1) == brushRandom(7, 3, 1) && brushRandom(7, 3, 1) != brushRandom(7, 4, 1));
    for (uint64_t i = 0; i < 200; ++i) {
        const float r = brushRandom(42, i, 6);
        CHECK(r >= 0 && r < 1);
    }
    // Dynamique de forme : gigue de taille 100 % avec diamètre minimal 50 % : rayons entre 10 et 20
    {
        Plane layer;
        BrushSettings b;
        b.size = 40;
        b.pressureSize = false;
        b.shapeDynamics.enabled = true;
        b.shapeDynamics.size.jitter = 1;
        b.shapeDynamics.size.minimum = 0.5f;
        b.seed = 11;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 100, 100});
        float lo = 1e9f, hi = 0;
        for (int k = 0; k < 100; ++k) {
            const auto dabs = stroke.dabsAt(50, 50, 1, 0);
            CHECK(dabs.size() == 1);
            lo = std::min(lo, dabs[0].radius);
            hi = std::max(hi, dabs[0].radius);
        }
        CHECK(lo >= 10 - 1e-3f && hi <= 20 + 1e-3f && hi - lo > 5);
        // Fondu de taille sur 10 pas, sans minimum : le diamètre baisse, puis le trait s'arrête
        BrushSettings f;
        f.size = 20;
        f.pressureSize = false;
        f.shapeDynamics.enabled = true;
        f.shapeDynamics.size.control = BrushControl::Fade;
        f.shapeDynamics.size.fadeSteps = 10;
        f.spacing = 0.1f;
        Plane faded;
        BrushStroke fs(faded, f, {0, 0, 0, 255}, false, {0, 0, 200, 100});
        fs.begin(10, 50, 1);
        fs.lineTo(190, 50, 1);
        CHECK(faded.pixels.pixel(10, 50).a > 0 && faded.pixels.pixel(150, 50).a == 0);
    }
    // Diffusion : avec les deux axes, les centres s'écartent jusqu'à un rayon fois la quantité ; Nombre : 4 tampons
    {
        Plane layer;
        BrushSettings b;
        b.size = 20;
        b.scattering.enabled = true;
        b.scattering.scatter.jitter = 2;
        b.scattering.bothAxes = true;
        b.scattering.count = 4;
        b.seed = 5;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 100, 100});
        float far = 0;
        for (int k = 0; k < 50; ++k) {
            const auto dabs = stroke.dabsAt(50, 50, 1, 0);
            CHECK(dabs.size() == 4);
            for (const auto& d : dabs) {
                CHECK(std::abs(d.x - 50) <= 20.01f && std::abs(d.y - 50) <= 20.01f);
                far = std::max(far, std::hypot(d.x - 50, d.y - 50));
            }
        }
        CHECK(far > 10);
        // Sans « Les deux axes » : perpendiculaire au trait (horizontal : seul y bouge)
        b.scattering.bothAxes = false;
        BrushStroke perp(layer, b, {0, 0, 0, 255}, false, {0, 0, 100, 100});
        for (const auto& d : perp.dabsAt(50, 50, 1, 0)) CHECK(std::abs(d.x - 50) < 1e-4f);
    }
    // Transfert : gigue d'opacité, plafond par tampon ; avec un seul tampon à 30 %, la couverture ne passe pas 30 %
    {
        Plane layer;
        BrushSettings b;
        b.size = 10;
        b.hardness = 1;
        b.pressureSize = false;
        b.transfer.enabled = true;
        b.transfer.opacity.minimum = 0.3f;
        b.transfer.opacity.control = BrushControl::PenPressure;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 40, 40});
        stroke.begin(20, 20, 0); // pression nulle : le minimum
        CHECK(std::abs(static_cast<int>(layer.pixels.pixel(20, 20).a) - 77) <= 1);
    }
    // Aérographe : flux 10 %, pointeur immobile ; la couverture monte avec le temps (10 tampons par seconde)
    {
        Plane layer;
        BrushSettings b;
        b.size = 10;
        b.hardness = 1;
        b.flow = 0.1f;
        b.pressureSize = false;
        b.buildUp = true;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 40, 40});
        stroke.begin(20, 20, 1);
        const int first = layer.pixels.pixel(20, 20).a;
        CHECK(first > 40 && first < 55); // deux tampons au clic : 1 - 0,9² = 19 %
        stroke.advanceTime(1000);         // une seconde : dix tampons de plus
        const int later = layer.pixels.pixel(20, 20).a;
        CHECK(later > 175 && later < 190); // 1 - 0,9¹² = 72 %, soit 183
        BrushSettings off = b;
        off.buildUp = false;
        Plane still;
        BrushStroke plain(still, off, {0, 0, 0, 255}, false, {0, 0, 40, 40});
        plain.begin(20, 20, 1);
        plain.advanceTime(1000);
        CHECK(std::abs(static_cast<int>(still.pixels.pixel(20, 20).a) - 26) <= 1); // sans aérographe : un seul tampon
    }
    // Bruit (règle de PhotoCraft) : intérieur dur et extérieur inchangés, bord adouci granuleux sans biais
    {
        const auto paint = [](bool noise, float hardness) {
            Plane layer;
            BrushSettings b;
            b.size = 60;
            b.hardness = hardness;
            b.noise = noise;
            b.seed = 17317;
            b.pressureSize = false;
            BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 500, 200});
            stroke.begin(100, 100, 1);
            stroke.lineTo(400, 100, 1);
            return layer;
        };
        const Plane plain = paint(false, 0), noisy = paint(true, 0);
        double sum = 0, squares = 0;
        int count = 0;
        for (int y = 48; y < 152; ++y)
            for (int x = 48; x < 452; ++x) {
                const double delta = static_cast<double>(plain.pixels.pixel(x, y).a) - noisy.pixels.pixel(x, y).a;
                sum += delta;
                squares += delta * delta;
                ++count;
            }
        const double mean = sum / count, deviation = std::sqrt(std::max(0.0, squares / count - mean * mean));
        CHECK(std::abs(mean) <= 2.0 && deviation >= 5 && deviation <= 20);
        const Plane hardPlain = paint(false, 1), hardNoisy = paint(true, 1);
        bool same = true;
        for (int y = 80; y < 120; ++y)
            for (int x = 100; x < 400; ++x) same = same && hardPlain.pixels.pixel(x, y) == hardNoisy.pixels.pixel(x, y);
        CHECK(same && noisy.pixels.pixel(100, 30).a == 0);
    }
    // Bords humides : un rond dur de 40 px, sans lissage : le centre à 59 %, le bord plus foncé que le centre
    {
        Plane layer;
        BrushSettings b;
        b.size = 40;
        b.hardness = 1;
        b.pressureSize = false;
        b.smoothing.amount = 0;
        b.wetEdges = true;
        BrushStroke stroke(layer, b, {0, 0, 0, 255}, false, {0, 0, 100, 100});
        stroke.begin(50, 50, 1);
        const int centre = layer.pixels.pixel(50, 50).a, rim = layer.pixels.pixel(68, 50).a;
        CHECK(std::abs(centre - 150) <= 2 && rim > centre);
        // Un second tampon au même endroit ne fonce pas l'intérieur : le bord reste plus foncé
        stroke.lineTo(52, 50, 1);
        CHECK(std::abs(static_cast<int>(layer.pixels.pixel(50, 50).a) - 150) <= 2);
    }
    // Dynamique de la couleur : premier plan / arrière-plan à 100 % : chaque tampon entre le rouge et le bleu
    {
        Plane layer;
        BrushSettings b;
        b.colorDynamics.enabled = true;
        b.colorDynamics.fgBg.jitter = 1;
        b.background = {0, 0, 255, 255};
        b.seed = 3;
        BrushStroke stroke(layer, b, {255, 0, 0, 255}, false, {0, 0, 40, 40});
        bool mixed = false;
        for (int k = 0; k < 30; ++k)
            for (const auto& d : stroke.dabsAt(20, 20, 1, 0)) {
                CHECK(d.color.g == 0 && d.color.r + d.color.b >= 250);
                mixed = mixed || (d.color.r > 50 && d.color.b > 50);
            }
        CHECK(mixed);
    }
}

static void testBrushAndHistory()
{
    Document d(400, 400);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("dessin");
    History h;
    h.reset(d, "Nouveau");

    BrushSettings s;
    s.size = 20;
    s.hardness = 1;
    {
        BrushStroke stroke(*d.activeLayer(), s, {0, 0, 255, 255}, false, d.bounds());
        Rect dirty = stroke.begin(100, 100, 1);
        dirty = dirty.united(stroke.lineTo(300, 100, 1)); // traverse la limite de tuile à x = 256
        CHECK(!dirty.empty() && dirty.x <= 90 && dirty.right() >= 310);
    }
    h.push(d, "Pinceau");
    CHECK((compositeAt(d, 200, 100) == Rgba8{0, 0, 255, 255}));
    CHECK((compositeAt(d, 260, 100) == Rgba8{0, 0, 255, 255}));
    CHECK((compositeAt(d, 200, 130) == Rgba8{255, 255, 255, 255}));

    // L'opacité plafonne sur tout le trait, même en repassant au même endroit
    s.opacity = 0.5f;
    {
        BrushStroke stroke(*d.activeLayer(), s, {255, 0, 0, 255}, false, d.bounds());
        stroke.begin(100, 300, 1);
        stroke.lineTo(200, 300, 1);
        stroke.lineTo(100, 300, 1);
    }
    const Rgba8 capped = compositeAt(d, 150, 300);
    CHECK(capped.r == 255 && capped.g >= 126 && capped.g <= 129);
    h.push(d, "Pinceau");

    // Gomme
    s.opacity = 1;
    {
        BrushStroke stroke(*d.activeLayer(), s, {}, true, d.bounds());
        stroke.begin(200, 100, 1);
    }
    CHECK((compositeAt(d, 200, 100) == Rgba8{255, 255, 255, 255}));
    h.push(d, "Gomme");

    CHECK(h.undo(d));
    CHECK((compositeAt(d, 200, 100) == Rgba8{0, 0, 255, 255}));
    CHECK(h.undo(d) && h.undo(d));
    CHECK(!h.canUndo());
    CHECK((compositeAt(d, 200, 100) == Rgba8{255, 255, 255, 255}));
    CHECK(h.redo(d));
    CHECK((compositeAt(d, 200, 100) == Rgba8{0, 0, 255, 255}));

    // Une nouvelle action abandonne les états rétablissables
    h.push(d, "Autre");
    CHECK(!h.canRedo() && h.count() == 3);
}

static void testLayers()
{
    Document d(32, 32);
    d.addLayer("a");
    d.addLayer("b");
    d.addLayer("c");
    CHECK(d.active() == 2);
    CHECK(d.moveLayer(2, 0) && d.layers()[0].name == "c");
    CHECK(d.duplicateLayer(0) == 1 && d.layerCount() == 4);
    CHECK(d.removeLayer(1) && d.layerCount() == 3);
    d.flatten("fond");
    CHECK(d.layerCount() == 1 && d.active() == 0);
    CHECK(!d.removeLayer(0)); // il reste toujours un calque
}

static void testMovedLayers()
{
    Document d(300, 300);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("carré");
    d.layer(1).pixels.fillRect({0, 0, 50, 50}, {255, 0, 0, 255});
    CHECK((compositeAt(d, 10, 10) == Rgba8{255, 0, 0, 255}));

    // Le calque se déplace sans copier ses pixels ; il peut sortir du document et y revenir intact
    d.moveLayerBy(1, 200, 100);
    CHECK((compositeAt(d, 10, 10) == Rgba8{255, 255, 255, 255}));
    CHECK((compositeAt(d, 210, 110) == Rgba8{255, 0, 0, 255}));
    CHECK((compositeAt(d, 249, 149) == Rgba8{255, 0, 0, 255}) && (compositeAt(d, 250, 150) == Rgba8{255, 255, 255, 255}));
    d.moveLayerBy(1, -230, -130); // en partie hors du document, en haut à gauche
    CHECK((compositeAt(d, 0, 0) == Rgba8{255, 0, 0, 255}) && (compositeAt(d, 20, 20) == Rgba8{255, 255, 255, 255}));
    CHECK(d.layer(1).pixelAt(-25, -25).a == 255);
    d.moveLayerBy(1, 30, 30);
    CHECK((compositeAt(d, 5, 5) == Rgba8{255, 0, 0, 255}));

    // Le pinceau peint aux coordonnées du document sur un calque déplacé, et s'arrête au bord du document
    d.moveLayerBy(1, 37, 41);
    BrushSettings s;
    s.size = 20;
    s.hardness = 1;
    {
        BrushStroke stroke(d.layer(1), s, {0, 255, 0, 255}, false, d.bounds());
        const Rect dirty = stroke.begin(295, 200, 1);
        CHECK(dirty.right() <= 300);
    }
    CHECK((compositeAt(d, 295, 200) == Rgba8{0, 255, 0, 255}));
    CHECK(d.layer(1).pixelAt(302, 200).a == 0); // rien de peint hors du document

    // Fusion de deux calques à des positions différentes : même image qu'avant la fusion
    std::vector<uint8_t> before(300 * 300 * 4), after(300 * 300 * 4);
    d.layer(1).opacity = 128;
    d.composite(d.bounds(), before.data(), 300 * 4);
    CHECK(d.mergeDown(1));
    d.composite(d.bounds(), after.data(), 300 * 4);
    CHECK(before == after);

    // Aplatir : ce qui dépasse est perdu
    d.addLayer("dehors");
    d.layer(1).pixels.fillRect({0, 0, 10, 10}, {0, 0, 255, 255});
    d.moveLayerBy(1, -5, -5);
    d.flatten("fond");
    CHECK((compositeAt(d, 2, 2) == Rgba8{0, 0, 255, 255}));
    CHECK(d.layer(0).x == 0 && d.layer(0).pixelAt(-2, -2).a == 0);
}

static void testSelection()
{
    Mask none(300, 200);
    CHECK(none.empty() && none.bounds().empty() && outline(none).empty());

    const Mask r = Mask::rect(300, 200, {10, 20, 30, 40});
    CHECK(!r.empty() && (r.bounds() == Rect{10, 20, 30, 40}));
    CHECK(r.at(10, 20) == 255 && r.at(39, 59) == 255 && r.at(40, 59) == 0 && r.at(9, 20) == 0);
    CHECK(outline(r).size() == 4); // les arêtes alignées sont fusionnées
    // Rectangle net : un rectangle (même sur plusieurs tuiles), pas une ellipse, deux rectangles ni un bord adouci
    CHECK(r.sharpRect() && Mask::rect(300, 200, {0, 0, 300, 200}).sharpRect() && Mask::rect(300, 200, {5, 5, 200, 150}).sharpRect() && !none.sharpRect());
    CHECK(!Mask::ellipse(300, 200, 10, 10, 60, 60, false).sharpRect());
    {
        Mask two = Mask::rect(300, 200, {10, 10, 20, 20});
        two.combine(Mask::rect(300, 200, {100, 10, 20, 20}), Mask::Op::Add);
        CHECK(!two.sharpRect());
        std::vector<uint8_t> soft(300 * 200, 0);
        for (int y = 10; y < 30; ++y)
            for (int x = 10; x < 30; ++x) soft[static_cast<size_t>(y) * 300 + x] = x == 10 ? 128 : 255;
        CHECK(!Mask::fromBytes(300, 200, soft.data(), 300).sharpRect());
    }

    // Rectangle dépassant du document : limité
    CHECK((Mask::rect(300, 200, {-50, -50, 100, 100}).bounds() == Rect{0, 0, 50, 50}));

    Mask all = Mask::all(300, 200);
    CHECK((all.bounds() == Rect{0, 0, 300, 200}));
    CHECK(all.at(299, 199) == 255 && all.at(300, 199) == 0);
    all.invert();
    CHECK(all.empty());

    // Intervertir un rectangle, à cheval sur deux tuiles
    Mask inv = Mask::rect(300, 200, {250, 10, 20, 20});
    inv.invert();
    CHECK(inv.at(255, 15) == 0 && inv.at(0, 0) == 255 && inv.at(299, 199) == 255);
    inv.invert();
    CHECK(inv == Mask::rect(300, 200, {250, 10, 20, 20}));

    // Ajouter, soustraire, intersecter
    Mask m = r;
    m.combine(Mask::rect(300, 200, {30, 20, 30, 40}), Mask::Op::Add);
    CHECK((m.bounds() == Rect{10, 20, 50, 40}));
    m.combine(Mask::rect(300, 200, {10, 20, 10, 40}), Mask::Op::Subtract);
    CHECK((m.bounds() == Rect{20, 20, 40, 40}));
    m.combine(Mask::rect(300, 200, {0, 0, 25, 25}), Mask::Op::Intersect);
    CHECK((m.bounds() == Rect{20, 20, 5, 5}));
    m.combine(Mask::rect(300, 200, {100, 100, 5, 5}), Mask::Op::Intersect);
    CHECK(m.empty());

    // Ellipse : centre plein, coins vides, bord lissé ou non
    const Mask e = Mask::ellipse(300, 200, 100, 50, 200, 150, true);
    CHECK(e.at(150, 100) == 255 && e.at(101, 51) == 0 && e.at(100, 100) > 0);
    CHECK((e.bounds() == Rect{100, 50, 100, 100}));
    bool soft = false;
    for (int x = 100; x < 200; ++x) soft = soft || (e.at(x, 60) > 0 && e.at(x, 60) < 255);
    CHECK(soft);
    const Mask hard = Mask::ellipse(300, 200, 100, 50, 200, 150, false);
    bool onlyHard = true;
    for (int y = 50; y < 150; ++y)
        for (int x = 100; x < 200; ++x) onlyHard = onlyHard && (hard.at(x, y) == 0 || hard.at(x, y) == 255);
    CHECK(onlyHard && hard.at(150, 100) == 255);

    // Polygone : triangle, puis « nœud papillon » (pair-impair)
    const Mask tri = Mask::polygon(300, 200, {{10, 10}, {110, 10}, {10, 110}}, false);
    CHECK(tri.at(20, 20) == 255 && tri.at(100, 100) == 0 && tri.at(10, 10) == 255);
    CHECK(Mask::polygon(300, 200, {{0, 0}, {10, 10}}, true).empty()); // pas assez de points

    // Le pinceau ne peint que dans la sélection
    Document d(300, 200);
    d.addLayer("dessin");
    d.setSelection(Mask::rect(300, 200, {100, 0, 50, 200}));
    BrushSettings s;
    s.size = 30;
    s.hardness = 1;
    {
        BrushStroke stroke(*d.activeLayer(), s, {255, 0, 0, 255}, false, d.bounds(), d.selection());
        stroke.begin(50, 100, 1);
        stroke.lineTo(250, 100, 1);
    }
    CHECK(compositeAt(d, 120, 100).a == 255 && compositeAt(d, 99, 100).a == 0 && compositeAt(d, 150, 100).a == 0);

    // La sélection suit l'historique
    History h;
    h.reset(d, "Sélection");
    d.clearSelection();
    h.push(d, "Désélectionner");
    CHECK(!d.hasSelection());
    CHECK(h.undo(d) && d.hasSelection() && d.selection().at(120, 5) == 255);

    // Une sélection d'une autre taille que le document est refusée
    d.setSelection(Mask::all(10, 10));
    CHECK(!d.hasSelection());
}

static void testFileFormat()
{
    Document d(600, 300);
    d.addLayer("Arrière-plan");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("dessin é");
    d.layer(1).pixels.fillRect({0, 0, 40, 40}, {0, 128, 0, 128});
    d.layer(1).opacity = 200;
    d.layer(1).visible = false;
    d.layer(1).blend = BlendMode::Exclusion;
    d.moveLayerBy(1, -20, 270); // dépasse du document
    d.setActive(0);
    d.setSelection(Mask::ellipse(600, 300, 10, 10, 300, 200, true));

    const std::vector<uint8_t> file = encodeDocument(d);
    CHECK(encodeDocument(d) == file); // même document, même fichier
    Document back;
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), back, error));
    CHECK(back.width() == 600 && back.height() == 300 && back.layerCount() == 2 && back.active() == 0);
    if (back.layerCount() == 2) {
        const Layer& l = back.layers()[1];
        CHECK(l.name == "dessin é" && l.opacity == 200 && !l.visible && l.blend == BlendMode::Exclusion);
        CHECK(l.x == -20 && l.y == 270);
        CHECK((l.pixelAt(-10, 280) == Rgba8{0, 128, 0, 128}));
        CHECK(l.pixels.allocatedTiles() == d.layers()[1].pixels.allocatedTiles());
        std::vector<uint8_t> a(600 * 300 * 4), b(600 * 300 * 4);
        d.layer(1).visible = back.layer(1).visible = true;
        d.composite(d.bounds(), a.data(), 600 * 4);
        back.composite(back.bounds(), b.data(), 600 * 4);
        CHECK(a == b);
    }
    CHECK(back.selection() == d.selection());

    // Fichiers invalides : refusés avec un message, sans plantage
    Document bad;
    CHECK(!decodeDocument(file.data(), 4, bad, error) && !error.empty());
    for (size_t cut : {size_t{12}, size_t{40}, file.size() / 2, file.size() - 1}) CHECK(!decodeDocument(file.data(), cut, bad, error));
    std::vector<uint8_t> wrong = file;
    wrong[0] = 'X';
    CHECK(!decodeDocument(wrong.data(), wrong.size(), bad, error));
    // Octets abîmés un par un dans l'en-tête et le premier calque : jamais de plantage
    for (size_t i = 8; i < std::min<size_t>(file.size(), 400); ++i) {
        std::vector<uint8_t> broken = file;
        broken[i] ^= 0xff;
        Document any;
        decodeDocument(broken.data(), broken.size(), any, error);
    }
}

static void testFills()
{
    Document d(300, 200);
    d.addLayer("fond");
    Layer& l = d.layer(0);

    // Couleur unie sur tout le document, puis à moitié opaque dans une sélection
    CHECK((fillColor(l, d.bounds(), {255, 255, 255, 255}, {}, {}) == d.bounds()));
    CHECK((l.pixelAt(0, 0) == Rgba8{255, 255, 255, 255}) && l.pixelAt(300, 0).a == 0);
    const Mask sel = Mask::rect(300, 200, {100, 50, 50, 50});
    FillOptions half;
    half.opacity = 0.5f;
    CHECK((fillColor(l, d.bounds(), {0, 0, 0, 255}, sel, half) == Rect{100, 50, 50, 50}));
    CHECK(l.pixelAt(120, 60).r >= 126 && l.pixelAt(120, 60).r <= 129 && l.pixelAt(99, 60).r == 255);

    // Mode de fusion : produit de rouge sur blanc donne rouge
    FillOptions multiply;
    multiply.mode = BlendMode::Multiply;
    fillColor(l, {0, 0, 10, 10}, {255, 0, 0, 255}, {}, multiply);
    CHECK((l.pixelAt(5, 5) == Rgba8{255, 0, 0, 255}));

    // Calque déplacé : le remplissage se fait aux coordonnées du document
    d.addLayer("haut");
    Layer& up = d.layer(1);
    up.x = -37;
    up.y = 23;
    fillColor(up, {10, 10, 20, 20}, {0, 255, 0, 255}, {}, {});
    CHECK((up.pixelAt(10, 10) == Rgba8{0, 255, 0, 255}) && up.pixelAt(9, 10).a == 0 && up.pixelAt(30, 29).a == 0);

    // Conserver les zones transparentes : seuls les pixels déjà peints changent, leur alpha reste
    fillColor(up, {40, 10, 10, 10}, {0, 255, 0, 255}, {}, half); // vert à 50 %
    FillOptions keep;
    keep.preserveTransparency = true;
    fillColor(up, d.bounds(), {255, 0, 0, 255}, {}, keep);
    CHECK((up.pixelAt(10, 10) == Rgba8{255, 0, 0, 255}));
    CHECK(up.pixelAt(100, 100).a == 0);
    const Rgba8 soft = up.pixelAt(45, 15);
    CHECK(soft.a >= 127 && soft.a <= 128 && soft.r == soft.a && soft.g == 0);

    // Effacer dans la sélection
    Layer& low = d.layer(0); // l n'est plus valable depuis l'ajout d'un calque
    CHECK(!clearPixels(low, d.bounds(), Mask::rect(300, 200, {0, 0, 5, 5})).empty());
    CHECK(low.pixelAt(2, 2).a == 0 && (low.pixelAt(5, 5) == Rgba8{255, 0, 0, 255}));
    Layer empty;
    CHECK(clearPixels(empty, d.bounds(), {}).empty() && empty.pixels.allocatedTiles() == 0);

    // Pot de peinture : image blanche de 40 × 30 coupée par un trait noir vertical
    std::vector<uint8_t> im(40 * 30 * 4, 255);
    for (int y = 0; y < 30; ++y)
        for (int c = 0; c < 3; ++c) im[(static_cast<size_t>(y) * 40 + 20) * 4 + static_cast<size_t>(c)] = 0;
    Mask left = floodRegion(im.data(), 40, 30, 160, 5, 5, 32, true, false);
    CHECK((left.bounds() == Rect{0, 0, 20, 30}));
    CHECK((floodRegion(im.data(), 40, 30, 160, 30, 5, 32, true, false).bounds() == Rect{21, 0, 19, 30}));
    Mask both = floodRegion(im.data(), 40, 30, 160, 5, 5, 32, false, false); // non contigu : les deux côtés
    CHECK(both.at(5, 5) == 255 && both.at(30, 5) == 255 && both.at(20, 5) == 0);
    CHECK((floodRegion(im.data(), 40, 30, 160, 5, 5, 255, true, false).bounds() == Rect{0, 0, 40, 30})); // tolérance maximale
    CHECK(floodRegion(im.data(), 40, 30, 160, 50, 5, 32, true, false).empty());                             // départ hors de l'image
    // Trait gris : avec le lissage, il est pris en partie ; sans, pas du tout
    for (int y = 0; y < 30; ++y)
        for (int c = 0; c < 3; ++c) im[(static_cast<size_t>(y) * 40 + 20) * 4 + static_cast<size_t>(c)] = 128;
    CHECK(floodRegion(im.data(), 40, 30, 160, 5, 5, 32, true, true).at(20, 5) == 128);
    CHECK(floodRegion(im.data(), 40, 30, 160, 5, 5, 32, true, false).at(20, 5) == 0);

    // Dégradé : positions pour chaque forme
    const PointF p0{100, 100}, p1{200, 100};
    CHECK(gradientPosition(GradientType::Linear, p0, p1, 50, 100) == 0 && gradientPosition(GradientType::Linear, p0, p1, 250, 100) == 1);
    CHECK(std::abs(gradientPosition(GradientType::Linear, p0, p1, 150, 30) - 0.5f) < 1e-4f);
    CHECK(std::abs(gradientPosition(GradientType::Radial, p0, p1, 100, 150) - 0.5f) < 1e-4f);
    CHECK(std::abs(gradientPosition(GradientType::Reflected, p0, p1, 50, 100) - 0.5f) < 1e-4f);
    CHECK(std::abs(gradientPosition(GradientType::Diamond, p0, p1, 125, 125) - 0.5f) < 1e-4f);
    CHECK(std::abs(gradientPosition(GradientType::Angle, p0, p1, 100, 150) - 0.25f) < 1e-4f);

    // Dégradé linéaire noir vers blanc, sans bruit : rampe régulière, limitée à la sélection
    Layer g;
    GradientOptions go;
    go.from = {0, 0, 0, 255};
    go.to = {255, 255, 255, 255};
    go.dither = false;
    fillGradient(g, d.bounds(), p0, p1, go, Mask::rect(300, 200, {0, 0, 300, 150}));
    CHECK(g.pixelAt(50, 10).r == 0 && g.pixelAt(250, 10).r == 255 && g.pixelAt(250, 10).a == 255);
    CHECK(g.pixelAt(150, 10).r == 126); // lu un pixel en haut à gauche du centre : 49,5 % (PhotoCraft)
    CHECK(g.pixelAt(150, 160).a == 0);
    go.reverse = true;
    go.dither = true;
    fillGradient(g, d.bounds(), p0, p1, go, {});
    CHECK(g.pixelAt(50, 10).r == 255 && g.pixelAt(250, 10).r == 0);
    CHECK(std::abs(g.pixelAt(150, 10).r - 128) <= 2); // le bruit ne dépasse pas un niveau

    // Extraction pour le presse-papiers : pixels multipliés par la sélection
    std::vector<uint8_t> px(4 * 2 * 4, 255);
    maskPixels(px.data(), {98, 50, 4, 2}, 16, sel);
    CHECK(px[3] == 0 && px[7] == 0 && px[11] == 255 && px[15] == 255);
}

static void testPyramid()
{
    // Document de 1000 × 600 : fond blanc, carré rouge de 512 px à cheval sur plusieurs tuiles
    Document d(1000, 600);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("carré");
    d.layer(1).pixels.fillRect({200, 0, 512, 512}, {255, 0, 0, 255});

    Pyramid p;
    p.reset(1000, 600);
    CHECK(p.levels() == 3); // 1000, 500, 250 : le dernier tient dans une tuile
    CHECK((p.extent(1) == Rect{0, 0, 500, 300}) && (p.extent(2) == Rect{0, 0, 250, 150}));
    CHECK(p.levelFor(1) == 0 && p.levelFor(4) == 0 && p.levelFor(0.5) == 1 && p.levelFor(0.6) == 0 && p.levelFor(0.3) == 1 && p.levelFor(0.01) == 2);
    CHECK(p.slot(0, 0, 0) == nullptr); // rien n'est calculé avant d'être demandé

    const auto pixel = [&p](int level, int x, int y) -> Rgba8 {
        const Pyramid::Slot* s = p.slot(level, x / kTile, y / kTile);
        if (!s || !s->tile) return {};
        const uint8_t* px = s->tile->at(x % kTile, y % kTile);
        return {px[0], px[1], px[2], px[3]};
    };

    // Niveau 0 : seules les tuiles demandées sont calculées, et elles valent l'image fusionnée
    p.prepare(d, 0, {0, 0, 300, 100});
    CHECK(p.slot(0, 0, 0) && p.slot(0, 1, 0) && !p.slot(0, 2, 0) && !p.slot(0, 0, 1));
    CHECK((pixel(0, 100, 50) == Rgba8{255, 255, 255, 255}) && (pixel(0, 260, 50) == Rgba8{255, 0, 0, 255}));

    // Niveau 2 : calcule les niveaux en dessous, moyenne les pixels (bord du carré : 200 / 4 = 50)
    p.prepare(d, 2, p.extent(2));
    CHECK((pixel(2, 10, 10) == Rgba8{255, 255, 255, 255}));
    CHECK((pixel(2, 50, 10) == Rgba8{255, 0, 0, 255}) && (pixel(2, 49, 10) == Rgba8{255, 255, 255, 255}));
    CHECK((pixel(2, 177, 127) == Rgba8{255, 0, 0, 255}) && (pixel(2, 178, 127) == Rgba8{255, 255, 255, 255}));
    CHECK((pixel(2, 249, 149) == Rgba8{255, 255, 255, 255})); // dernier pixel : pas de frange sombre au bord
    CHECK(p.slot(0, 3, 2) != nullptr); // tout le niveau 0 a été calculé au passage

    // Une modification n'invalide que les tuiles touchées, à tous les niveaux
    const uint64_t far = p.slot(0, 3, 2)->version, top = p.slot(2, 0, 0)->version;
    d.layer(1).pixels.fillRect({0, 0, 8, 8}, {0, 0, 255, 255});
    p.invalidate({0, 0, 8, 8});
    CHECK(!p.slot(0, 0, 0) && !p.slot(1, 0, 0) && !p.slot(2, 0, 0));
    CHECK(p.slot(0, 3, 2) && p.slot(0, 1, 0));
    p.prepare(d, 2, p.extent(2));
    CHECK((pixel(2, 0, 0) == Rgba8{0, 0, 255, 255}) && (pixel(2, 1, 1) == Rgba8{0, 0, 255, 255}) && (pixel(2, 2, 2) == Rgba8{255, 255, 255, 255}));
    CHECK(p.slot(0, 3, 2)->version == far && p.slot(2, 0, 0)->version != top);

    // Document vide et immense : aucune tuile n'est allouée, quel que soit le niveau
    Document big(30000, 30000);
    big.addLayer("vide");
    Pyramid bp;
    bp.reset(30000, 30000);
    CHECK(bp.levels() == 8);
    bp.prepare(big, bp.levels() - 1, bp.extent(bp.levels() - 1));
    CHECK(bp.allocatedTiles() == 0);
    CHECK(bp.slot(bp.levels() - 1, 0, 0) && !bp.slot(bp.levels() - 1, 0, 0)->tile);

    // Dimensions impaires : 5 × 3 pixels deviennent 3 × 2 sans perdre le dernier pixel
    Document odd(5, 3);
    odd.addLayer("plein");
    odd.layer(0).pixels.fillRect(odd.bounds(), {10, 20, 30, 255});
    Pyramid op;
    op.reset(5, 3);
    CHECK(op.levels() == 1); // tient déjà dans une tuile
}

static void testGeometry()
{
    // Document de 400 × 300 : fond blanc, carré rouge de 100 px en (50, 20), point bleu en (60, 30)
    const auto make = [] {
        Document d(400, 300);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("carré");
        d.layer(1).pixels.fillRect({50, 20, 100, 100}, {255, 0, 0, 255});
        d.layer(1).pixels.fillRect({60, 30, 1, 1}, {0, 0, 255, 255});
        return d;
    };
    const Rgba8 white{255, 255, 255, 255}, red{255, 0, 0, 255}, blue{0, 0, 255, 255};

    Document d = make();
    CHECK((contentBounds(d.layer(1)) == Rect{50, 20, 100, 100}));
    d.moveLayerBy(1, -300, 7);
    CHECK((contentBounds(d.layer(1)) == Rect{-250, 27, 100, 100}));
    CHECK(contentBounds(Layer{}).empty());

    // Recadrage en supprimant les pixels : le document rétrécit, les calques sont coupés, la sélection suit
    d = make();
    d.setSelection(Mask::rect(400, 300, {100, 0, 100, 300}));
    cropDocument(d, {40, 10, 200, 150}, true);
    CHECK(d.width() == 200 && d.height() == 150);
    CHECK((compositeAt(d, 10, 10) == red) && (compositeAt(d, 20, 20) == blue) && (compositeAt(d, 5, 5) == white));
    CHECK((contentBounds(d.layer(0)) == Rect{0, 0, 200, 150})); // le fond ne dépasse plus
    CHECK((d.selection().bounds() == Rect{60, 0, 100, 150}));
    // Sans supprimer : ce qui sort est gardé hors champ et revient avec « Tout faire apparaître »
    d = make();
    cropDocument(d, {100, 50, 100, 100}, false);
    CHECK(d.width() == 100 && (compositeAt(d, 10, 10) == red));
    CHECK((revealAllBounds(d) == Rect{-100, -50, 400, 300}));
    cropDocument(d, revealAllBounds(d), false);
    CHECK(d.width() == 400 && d.height() == 300 && (compositeAt(d, 60, 30) == blue) && (compositeAt(d, 399, 299) == white));
    // Zone de travail agrandie : rectangle qui dépasse du document, la marge est transparente
    cropDocument(d, {-50, -50, 500, 400}, true);
    CHECK(d.width() == 500 && compositeAt(d, 10, 10).a == 0 && (compositeAt(d, 110, 80) == blue));

    // Symétries et rotations du document
    d = make();
    turnDocument(d, Turn::FlipHorizontal);
    CHECK((compositeAt(d, 399 - 60, 30) == blue) && (contentBounds(d.layer(1)) == Rect{250, 20, 100, 100}));
    turnDocument(d, Turn::FlipHorizontal);
    CHECK((compositeAt(d, 60, 30) == blue));
    turnDocument(d, Turn::FlipVertical);
    CHECK((compositeAt(d, 60, 299 - 30) == blue));
    d = make();
    turnDocument(d, Turn::Rotate180);
    CHECK((compositeAt(d, 399 - 60, 299 - 30) == blue) && d.width() == 400);
    d = make();
    d.setSelection(Mask::rect(400, 300, {0, 0, 400, 10})); // bande du haut
    turnDocument(d, Turn::Rotate90Cw);
    CHECK(d.width() == 300 && d.height() == 400);
    CHECK((compositeAt(d, 299 - 30, 60) == blue) && (compositeAt(d, 0, 0) == white) && (compositeAt(d, 299, 399) == white));
    CHECK((d.selection().bounds() == Rect{290, 0, 10, 400})); // la bande du haut passe à droite
    turnDocument(d, Turn::Rotate90Ccw);
    CHECK(d.width() == 400 && (compositeAt(d, 60, 30) == blue) && (d.selection().bounds() == Rect{0, 0, 400, 10}));
    // Quatre quarts de tour : retour à l'image de départ
    std::vector<uint8_t> before(400 * 300 * 4), after(400 * 300 * 4);
    d.composite(d.bounds(), before.data(), 1600);
    for (int i = 0; i < 4; ++i) turnDocument(d, Turn::Rotate90Cw);
    d.composite(d.bounds(), after.data(), 1600);
    CHECK(before == after);

    // Rotation d'un calque autour du centre de son contenu
    d = make();
    turnLayer(d.layer(1), Turn::Rotate180);
    CHECK((contentBounds(d.layer(1)) == Rect{50, 20, 100, 100}) && (compositeAt(d, 139, 109) == blue));
    turnLayer(d.layer(1), Turn::FlipHorizontal);
    CHECK((compositeAt(d, 60, 109) == blue));
    Layer bar;
    bar.pixels.fillRect({100, 100, 40, 10}, red);
    turnLayer(bar, Turn::Rotate90Cw);
    CHECK((contentBounds(bar) == Rect{115, 85, 10, 40})); // même centre (120, 105)

    // Taille de l'image : moitié, puis double
    d = make();
    d.setSelection(Mask::rect(400, 300, {0, 0, 200, 300}));
    resizeDocument(d, 200, 150, Resample::Bicubic);
    CHECK(d.width() == 200 && d.height() == 150);
    CHECK((compositeAt(d, 50, 30) == red) && (compositeAt(d, 10, 5) == white) && (compositeAt(d, 199, 149) == white));
    CHECK((contentBounds(d.layer(1)) == Rect{25, 10, 50, 50}));
    CHECK(!d.hasSelection()); // la sélection tombe, comme dans Photoshop (PhotoCraft d6475da125)
    const Rgba8 mixed = compositeAt(d, 30, 15); // le point bleu, moyenné avec trois pixels rouges
    CHECK(mixed.b > 40 && mixed.r > 150 && mixed.a == 255);
    d = make();
    resizeDocument(d, 800, 600, Resample::Nearest);
    CHECK((compositeAt(d, 120, 60) == blue) && (compositeAt(d, 121, 61) == blue) && (compositeAt(d, 122, 60) == red));
    CHECK((compositeAt(d, 0, 0) == white) && (compositeAt(d, 799, 599) == white));
    d = make();
    resizeDocument(d, 800, 600, Resample::Bilinear);
    CHECK((compositeAt(d, 799, 599) == white) && (compositeAt(d, 200, 100) == red)); // pas de frange au bord du document
    CHECK((contentBounds(d.layer(0)) == Rect{0, 0, 800, 600}));
    d = make();
    resizeDocument(d, 1, 1, Resample::Bicubic);
    CHECK(d.width() == 1 && compositeAt(d, 0, 0).a == 255);
    // Proportions modifiées
    d = make();
    resizeDocument(d, 800, 300, Resample::Bicubic);
    CHECK((contentBounds(d.layer(1)) == Rect{100, 20, 200, 100}));

    // Rognage
    d = make();
    d.layer(0).visible = false; // il ne reste que le carré sur fond transparent
    CHECK((trimBounds(d, TrimBasis::Transparent, {}) == Rect{50, 20, 100, 100}));
    CHECK((trimBounds(d, TrimBasis::Transparent, {true, false, false, true}) == Rect{0, 20, 150, 280}));
    d.layer(0).visible = true;
    CHECK((trimBounds(d, TrimBasis::TopLeftColor, {}) == Rect{50, 20, 100, 100}));
    CHECK((trimBounds(d, TrimBasis::BottomRightColor, {}) == Rect{50, 20, 100, 100}));
    d.layer(1).visible = false;
    CHECK(trimBounds(d, TrimBasis::TopLeftColor, {}).empty()); // image uniforme

    // L'historique rend au document sa taille
    d = make();
    History h;
    h.reset(d, "Ouvrir");
    cropDocument(d, {0, 0, 100, 100}, true);
    h.push(d, "Recadrer");
    CHECK(h.undo(d) && d.width() == 400 && d.height() == 300 && (compositeAt(d, 399, 299) == white));
    CHECK(h.redo(d) && d.width() == 100);
}

// Rééchantillonnage des transformations (PhotoCraft, transform/tests.rs)
static void testProjection()
{
    const auto quad = [](double x0, double y0, double x1, double y1) { return Quad{{{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}}; };
    // 200 % en bicubique : le même dépassement de part et d'autre d'un bord gris 64 / 192 que Photoshop
    Layer edge;
    edge.pixels.fillRect({0, 0, 32, 64}, {64, 64, 64, 255});
    edge.pixels.fillRect({32, 0, 32, 64}, {192, 192, 192, 255});
    const Layer twice = projectPixels(edge, *Homography::rectToQuad({0, 0, 64, 64}, quad(-32, -32, 96, 96)), Resample::Bicubic);
    const int want[10] = {64, 64, 64, 60, 51, 93, 163, 206, 197, 192};
    for (int i = 0; i < 10; ++i) CHECK(std::abs(twice.pixelAt(26 + i, 50).r - want[i]) <= 2);
    // Une colonne d'un pixel étirée cent fois reste pleine jusqu'au bord
    Layer column;
    column.pixels.fillRect({0, 0, 1, 4}, {0, 255, 0, 255});
    for (const Resample m : {Resample::Bicubic, Resample::Bilinear}) {
        const Layer wide = projectPixels(column, *Homography::rectToQuad({0, 0, 1, 4}, quad(0, 0, 100, 4)), m);
        CHECK((contentBounds(wide) == Rect{0, 0, 100, 4}));
        for (const int x : {0, 1, 25, 50, 75, 99}) CHECK(wide.pixelAt(x, 0).a == 255 && wide.pixelAt(x, 3).a == 255);
    }
    // Un bord doux tourné garde sa couleur : pas de frange sombre ni claire
    Layer soft;
    for (int x = 0; x < 20; ++x) {
        const uint8_t a = static_cast<uint8_t>(x * 255 / 19);
        soft.pixels.fillRect({x, 0, 1, 20}, {a, static_cast<uint8_t>(a / 2), 0, a});
    }
    const Layer turned = transformedLayer(soft, {std::cos(0.4), std::sin(0.4), -std::sin(0.4), std::cos(0.4), 30, 30}, Resample::Bicubic);
    const Rect b = contentBounds(turned);
    for (int y = b.y; y < b.bottom(); ++y)
        for (int x = b.x; x < b.right(); ++x)
            if (const Rgba8 p = turned.pixelAt(x, y); p.a > 0) CHECK(p.a - p.r <= 1 && std::abs(p.r - 2 * p.g) <= 4);
    // Une torsion très fuyante garde tout son quadrilatère et n'en sort pas
    Layer square;
    square.pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
    const Layer steep = projectPixels(square, *Homography::rectToQuad({0, 0, 100, 100}, {{{0, 0}, {300, 0}, {155, 155}, {0, 300}}}), Resample::Nearest);
    for (const auto& [x, y] : {std::pair{20, 20}, {252, 14}, {252, 42}, {14, 252}, {42, 252}}) CHECK(steep.pixelAt(x, y).a == 255);
    for (const auto& [x, y] : {std::pair{200, 200}, {280, 100}, {100, 280}}) CHECK(steep.pixelAt(x, y).a == 0);
    // Au-delà de l'horizon (quadrilatère concave), seul le côté de devant se dessine, sans copie en miroir
    const Homography past = *Homography::rectToQuad({0, 0, 100, 100}, {{{0, 0}, {300, 0}, {60, 60}, {0, 300}}});
    const Homography back = *past.inverted();
    const auto side = [](const Homography& h, double x, double y) { return h.m[6] * x + h.m[7] * y + h.m[8]; };
    ProjectionOptions clip;
    clip.clip = Rect{-400, -400, 1100, 1100};
    const Layer front = projectPixels(square, past, Resample::Bilinear, clip);
    int drawn = 0, behind = 0;
    for (int y = -400; y < 700; ++y)
        for (int x = -400; x < 700; ++x)
            if (front.pixelAt(x, y).a) ++drawn, behind += side(back, x + 0.5, y + 0.5) * side(past, 50, 50) <= 0;
    CHECK(drawn > 1000 && behind == 0);
}

static void testTransform()
{
    const Rgba8 red{255, 0, 0, 255}, blue{0, 0, 255, 255};
    const auto pixel = [](const Layer& l, int x, int y) { return l.pixelAt(x, y); };
    Layer l;
    l.name = "carré";
    l.opacity = 128;
    l.pixels.fillRect({10, 20, 40, 30}, red);
    l.pixels.fillRect({10, 20, 1, 1}, blue); // coin haut gauche repérable

    // Calculs de la transformation
    const Affine r90{0, 1, -1, 0, 0, 0}; // quart de tour horaire autour de l'origine
    CHECK(r90.invertible() && (r90 * r90.inverted()).isIdentity());
    CHECK((mappedBounds({10, 20, 40, 30}, r90) == Rect{-50, 10, 30, 40}));
    CHECK((mappedBounds({0, 0, 10, 10}, Affine{0.5, 0, 0, 0.5, 0, 0}) == Rect{0, 0, 5, 5}));
    CHECK(!(Affine{1, 2, 2, 4, 0, 0}.invertible()));
    const Affine t = Affine::translation(5, 0) * Affine{2, 0, 0, 2, 0, 0}; // agrandir puis déplacer
    CHECK(t.map(1, 1).x == 7 && t.map(1, 1).y == 2);

    // Identité et déplacement entier : pixels identiques, quel que soit le rééchantillonnage
    for (Resample m : {Resample::Nearest, Resample::Bilinear, Resample::Bicubic}) {
        const Layer same = transformedLayer(l, {}, m);
        CHECK((contentBounds(same) == Rect{10, 20, 40, 30}) && (pixel(same, 10, 20) == blue) && (pixel(same, 30, 30) == red));
        const Layer moved = transformedLayer(l, Affine::translation(-15, 7), m);
        CHECK((contentBounds(moved) == Rect{-5, 27, 40, 30}) && (pixel(moved, -5, 27) == blue));
    }
    const Layer same = transformedLayer(l, {}, Resample::Bicubic);
    CHECK(same.name == "carré" && same.opacity == 128); // les propriétés sont gardées

    // Quart de tour : même résultat que la rotation exacte du calque
    Layer turned = l;
    turnLayer(turned, Turn::Rotate90Cw);
    const Rect tb = contentBounds(turned);
    // turnLayer tourne autour du centre (30, 35) : x' = 30 + 35 - y, y' = 35 - 30 + x
    const Affine around = Affine::translation(65, 5) * r90;
    const Layer rotated = transformedLayer(l, around, Resample::Bicubic);
    CHECK((contentBounds(rotated) == tb));
    bool equal = true;
    for (int y = tb.y; y < tb.bottom(); ++y)
        for (int x = tb.x; x < tb.right(); ++x) equal = equal && (pixel(rotated, x, y) == pixel(turned, x, y));
    CHECK(equal);

    // Agrandissement ×2 au plus proche : chaque pixel devient un carré de 2 × 2
    const Layer big = transformedLayer(l, Affine{2, 0, 0, 2, 0, 0}, Resample::Nearest);
    CHECK((contentBounds(big) == Rect{20, 40, 80, 60}));
    CHECK((pixel(big, 20, 40) == blue) && (pixel(big, 21, 41) == blue) && (pixel(big, 22, 40) == red));
    // Agrandissement bicubique (règle de PhotoCraft) : intérieur plein, le bord reste sur le quadrilatère transformé —
    // le dernier pixel est plein, rien ne déborde ; un demi-pixel de décalage donne un bord à moitié couvert
    const Layer smooth = transformedLayer(l, Affine{2, 0, 0, 2, 0, 0}, Resample::Bicubic);
    CHECK(((pixel(smooth, 60, 70) == red) && pixel(smooth, 99, 70).a == 255 && pixel(smooth, 100, 70).a == 0));
    CHECK((contentBounds(smooth) == Rect{20, 40, 80, 60}));
    const Layer half = transformedLayer(l, Affine{2, 0, 0, 2, 0.5, 0}, Resample::Bicubic);
    CHECK(std::abs(pixel(half, 100, 70).a - 128) <= 2 && pixel(half, 101, 70).a == 0);
    // Forte réduction : la moyenne est juste (pas de pixel sauté)
    Layer stripes;
    for (int x = 0; x < 64; x += 2) stripes.pixels.fillRect({x, 0, 1, 64}, {255, 255, 255, 255});
    const Layer small = transformedLayer(stripes, Affine{0.125, 0, 0, 0.125, 0, 0}, Resample::Bicubic);
    CHECK((contentBounds(small).w <= 10) && std::abs(pixel(small, 4, 4).a - 128) <= 2);
    // Rotation quelconque : la surface est gardée
    const double angle = 0.5;
    const Affine rot{std::cos(angle), std::sin(angle), -std::sin(angle), std::cos(angle), 100, 100};
    const Layer any = transformedLayer(l, rot, Resample::Bilinear);
    double area = 0;
    const Rect ab = contentBounds(any);
    for (int y = ab.y; y < ab.bottom(); ++y)
        for (int x = ab.x; x < ab.right(); ++x) area += pixel(any, x, y).a / 255.0;
    CHECK(std::abs(area - 1200) < 12);
    // Transformation non inversible : calque vide
    CHECK((contentBounds(transformedLayer(l, Affine{0, 0, 0, 0, 0, 0}, Resample::Bicubic)).empty()));

    // Masque : même transformation, coupé au document
    const Mask m = Mask::rect(100, 100, {10, 10, 20, 20});
    const Mask moved = transformedMask(m, Affine::translation(30, 5), Resample::Bilinear, 100, 100);
    CHECK((moved.bounds() == Rect{40, 15, 20, 20}) && moved.at(40, 15) == 255 && moved.at(39, 15) == 0);
    const Mask out = transformedMask(m, Affine::translation(85, 0), Resample::Bilinear, 100, 100);
    CHECK((out.bounds() == Rect{95, 10, 5, 20}));

    // Fusion en mode Normal à des positions différentes
    Layer under;
    under.x = 5;
    under.pixels.fillRect({0, 0, 20, 20}, blue);
    Layer over;
    over.x = 10;
    over.y = 10;
    over.pixels.fillRect({0, 0, 20, 20}, {128, 0, 0, 128}); // rouge à moitié transparent, prémultiplié
    compositeOver(under, over);
    CHECK(((under.pixelAt(6, 1) == blue) && (under.pixelAt(12, 12) == Rgba8{128, 0, 127, 255}) && (under.pixelAt(29, 29) == Rgba8{128, 0, 0, 128})));
}

static void testLayerMasks()
{
    const Rgba8 white{255, 255, 255, 255}, red{255, 0, 0, 255}, black{0, 0, 0, 255};

    // Tampon dont les tuiles absentes valent un gris opaque
    TileBuffer gray;
    gray.setFillValue({200, 200, 200, 255});
    CHECK((gray.pixel(-1000, 5000) == Rgba8{200, 200, 200, 255}));
    gray.fillRect({10, 10, 5, 5}, black);
    CHECK((gray.pixel(10, 10) == black) && (gray.pixel(9, 10) == Rgba8{200, 200, 200, 255}));
    uint8_t px[4 * 3];
    gray.readRect({9, 10, 3, 1}, px, 12);
    CHECK(px[0] == 200 && px[3] == 255 && px[4] == 0);
    gray.clip({0, 0, 12, 12});
    CHECK((gray.pixel(11, 11) == black) && (gray.pixel(12, 12) == Rgba8{200, 200, 200, 255}));
    gray.fillRect({0, 0, 300, 300}, {200, 200, 200, 255});
    gray.pruneEmpty();
    CHECK(gray.allocatedTiles() == 0);
    CHECK(LayerMask().value(5, 5) == 255 && LayerMask(0).value(-7, 3) == 0);
    // Niveaux relevés par PhotoCraft : rouge 76, bleu 28, vert 200 → 118 ; les gris ne changent pas
    CHECK((maskGray({255, 0, 0, 255}) == Rgba8{76, 76, 76, 255}) && (maskGray(white) == white));
    CHECK(maskGray({0, 0, 255, 255}).r == 28 && maskGray({0, 200, 0, 255}).r == 118 && maskGray({77, 77, 77, 255}).r == 77);

    // Document : fond blanc, calque rouge plein ; masque d'après une sélection
    const auto make = [&] {
        Document d(100, 80);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), white);
        d.addLayer("rouge");
        d.layer(1).pixels.fillRect(d.bounds(), red);
        return d;
    };
    Document d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {10, 10, 30, 20}), true); // faire apparaître la sélection
    CHECK((compositeAt(d, 20, 20) == red) && (compositeAt(d, 5, 5) == white) && (compositeAt(d, 90, 70) == white));
    CHECK(d.layer(1).mask->outside() == 0);
    d.layer(1).mask->enabled = false;
    CHECK((compositeAt(d, 5, 5) == red));
    d.layer(1).mask->enabled = true;
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {10, 10, 30, 20}), false); // masquer la sélection
    CHECK((compositeAt(d, 20, 20) == white) && (compositeAt(d, 5, 5) == red));

    // Peindre en noir sur un masque blanc cache le calque à cet endroit ; en gris, à moitié
    d = make();
    d.layer(1).mask = LayerMask();
    BrushSettings hard;
    hard.size = 10;
    hard.hardness = 1;
    {
        BrushStroke stroke(*d.layer(1).mask, hard, black, false, d.bounds());
        stroke.begin(50, 40, 1);
    }
    CHECK((compositeAt(d, 50, 40) == white) && (compositeAt(d, 70, 40) == red));
    fillColor(*d.layer(1).mask, d.bounds(), {128, 128, 128, 255}, Mask::rect(100, 80, {0, 0, 10, 10}), {});
    CHECK((compositeAt(d, 5, 5) == Rgba8{255, 127, 127, 255}));

    // Masque lié : il suit le calque ; délié, il reste en place
    d.moveLayerBy(1, 20, 0);
    CHECK(d.layer(1).mask->x == 20 && (compositeAt(d, 70, 40) == white));
    d.layer(1).mask->linked = false;
    d.moveLayerBy(1, -20, 0);
    CHECK(d.layer(1).mask->x == 20 && d.layer(1).x == 0);
    d.moveMaskBy(1, -20, 0);
    CHECK(d.layer(1).mask->x == 0 && (compositeAt(d, 50, 40) == white));

    // Appliquer : les pixels prennent le masque, qui disparaît
    applyLayerMask(d.layer(1));
    CHECK(!d.layer(1).mask && d.layer(1).pixelAt(50, 40).a == 0 && (compositeAt(d, 50, 40) == white) && (compositeAt(d, 5, 5) == Rgba8{255, 127, 127, 255}));
    // Un masque désactivé est seulement retiré
    d.layer(1).mask = LayerMask(0);
    d.layer(1).mask->enabled = false;
    applyLayerMask(d.layer(1));
    CHECK(!d.layer(1).mask && (compositeAt(d, 70, 40) == red));

    // Fusionner avec le calque inférieur applique le masque
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {0, 0, 50, 80}), true);
    CHECK(d.mergeDown(1));
    CHECK(d.layerCount() == 1 && !d.layer(0).mask && (d.layer(0).pixelAt(10, 10) == red) && (d.layer(0).pixelAt(60, 10) == white));

    // D'après la transparence : même image, mais le calque devient opaque
    Layer soft;
    soft.pixels.fillRect({0, 0, 4, 4}, {64, 0, 0, 128}); // rouge à moitié transparent
    soft.mask = maskFromTransparency(soft);
    CHECK(soft.mask->value(1, 1) == 128 && soft.mask->value(10, 10) == 0);
    CHECK((soft.pixelAt(1, 1) == Rgba8{128, 0, 0, 255}));

    // Sélections d'après le masque et d'après la transparence (Ctrl + clic sur une vignette)
    LayerMask m = maskFromSelection(Mask::rect(100, 80, {10, 10, 30, 20}), true);
    CHECK((selectionFromMask(m, 100, 80).bounds() == Rect{10, 10, 30, 20}));
    CHECK((selectionFromMask(LayerMask(), 100, 80).bounds() == Rect{0, 0, 100, 80}));
    CHECK((selectionFromLayer(soft, 100, 80).bounds() == Rect{0, 0, 4, 4}) && selectionFromLayer(soft, 100, 80).at(1, 1) == 255);

    // Calque d'écart : aller et retour sans perte
    m.pixels.fillRect({20, 15, 3, 3}, {77, 77, 77, 255});
    LayerMask back(0);
    setMaskFromLayer(back, maskAsLayer(m));
    CHECK(back.value(21, 16) == 77 && back.value(12, 12) == 255 && back.value(5, 5) == 0 && back.value(-300, 900) == 0);

    // Géométrie : le masque suit le document et le calque
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {0, 0, 10, 10}), true); // coin haut gauche visible
    cropDocument(d, {5, 5, 50, 50}, true);
    CHECK((compositeAt(d, 2, 2) == red) && (compositeAt(d, 6, 6) == white));
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {0, 0, 10, 10}), true);
    turnDocument(d, Turn::Rotate90Cw); // le coin haut gauche passe en haut à droite
    CHECK(d.width() == 80 && (compositeAt(d, 75, 5) == red) && (compositeAt(d, 5, 5) == white));
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {0, 0, 10, 10}), true);
    resizeDocument(d, 200, 160, Resample::Bicubic);
    CHECK((compositeAt(d, 10, 10) == red) && (compositeAt(d, 30, 30) == white) && (compositeAt(d, 150, 150) == white));
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {0, 0, 10, 10}), true);
    turnLayer(d.layer(1), Turn::FlipHorizontal); // autour du centre du calque, qui couvre tout le document
    CHECK((compositeAt(d, 95, 5) == red) && (compositeAt(d, 5, 5) == white));
    d.layer(1).mask->linked = false;
    turnLayer(d.layer(1), Turn::FlipHorizontal); // délié : le masque ne bouge pas
    CHECK((compositeAt(d, 95, 5) == red) && (compositeAt(d, 5, 5) == white));
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {0, 0, 10, 10}), true);
    rotateDocument(d, 180, Resample::Bilinear);
    CHECK(d.width() == 100 && (compositeAt(d, 95, 75) == red) && (compositeAt(d, 5, 5) == white));
    LayerMask moved = maskFromSelection(Mask::rect(100, 80, {0, 0, 10, 10}), true);
    transformMask(moved, Affine::translation(30, 0), Resample::Bilinear);
    CHECK(moved.value(35, 5) == 255 && moved.value(5, 5) == 0 && moved.outside() == 0);

    // Enregistrement : le masque et ses réglages reviennent tels quels
    d = make();
    d.layer(1).mask = maskFromSelection(Mask::rect(100, 80, {10, 10, 30, 20}), false);
    d.layer(1).mask->enabled = false;
    d.layer(1).mask->linked = false;
    d.layer(1).mask->x = 3;
    const std::vector<uint8_t> file = encodeDocument(d);
    Document read(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), read, error));
    CHECK(read.layer(1).mask && !read.layer(0).mask);
    const LayerMask& rm = *read.layer(1).mask;
    CHECK(rm.outside() == 255 && !rm.enabled && !rm.linked && rm.x == 3 && rm.value(20, 20) == 0 && rm.value(60, 60) == 255);

    // L'historique garde le masque
    d = make();
    History h;
    h.reset(d, "Ouvrir");
    d.layer(1).mask = LayerMask(0);
    h.push(d, "Ajouter un masque");
    CHECK((compositeAt(d, 5, 5) == white));
    CHECK(h.undo(d) && !d.layer(1).mask && (compositeAt(d, 5, 5) == red));
    CHECK(h.redo(d) && d.layer(1).mask);
}

static void testLocks()
{
    // Pinceau sur un calque aux pixels transparents verrouillés : les couleurs changent, l'alpha jamais
    Layer l;
    l.pixels.fillRect({0, 0, 10, 10}, {128, 0, 0, 128}); // rouge à moitié transparent
    BrushSettings hard;
    hard.size = 40;
    hard.hardness = 1;
    {
        BrushStroke stroke(l, hard, {0, 0, 255, 255}, false, {-100, -100, 200, 200});
        stroke.setPreserveTransparency(true);
        stroke.begin(5, 5, 1);
    }
    CHECK((l.pixelAt(5, 5) == Rgba8{0, 0, 128, 128}) && l.pixelAt(15, 5).a == 0);
    // La gomme peint alors sa couleur au lieu d'effacer
    {
        BrushStroke stroke(l, hard, {255, 255, 255, 255}, true, {-100, -100, 200, 200});
        stroke.setPreserveTransparency(true);
        stroke.begin(5, 5, 1);
    }
    CHECK((l.pixelAt(5, 5) == Rgba8{128, 128, 128, 128}));

    l.locks = LockAll;
    CHECK(l.transparencyLocked() && l.pixelsLocked() && l.positionLocked());
    l.locks = LockPosition;
    CHECK(!l.transparencyLocked() && !l.pixelsLocked() && l.positionLocked());

    // Les verrous sont enregistrés
    Document d(20, 20);
    d.addLayer("a");
    d.layer(0).locks = LockTransparency | LockPosition;
    const std::vector<uint8_t> file = encodeDocument(d);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), back, error) && back.layer(0).locks == (LockTransparency | LockPosition));
}

static void testGroups()
{
    const Rgba8 white{255, 255, 255, 255}, red{255, 0, 0, 255}, blue{0, 0, 255, 255};
    const auto names = [](const Document& d) {
        std::string out;
        for (const Layer& l : d.layers()) out += std::string(static_cast<size_t>(l.depth), '-') + l.name + (l.group ? "/" : "") + " ";
        return out;
    };
    // fond, puis un groupe qui contient « rouge » (à gauche) et « bleu » (au centre)
    Document d(100, 100);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), white);
    CHECK(d.addGroup("G") == 1 && d.isGroup(1) && d.layer(1).blend == BlendMode::PassThrough);
    CHECK(d.addLayer("rouge") == 1 && d.depth(1) == 1); // en haut du groupe ouvert
    d.layer(1).pixels.fillRect({0, 0, 50, 100}, red);
    d.setActive(1);
    CHECK(d.addLayer("bleu") == 2 && d.depth(2) == 1);
    d.layer(2).pixels.fillRect({40, 40, 20, 20}, blue);
    CHECK(names(d) == "fond -rouge -bleu G/ " && d.validTree());
    CHECK(d.parentOf(1) == 3 && d.parentOf(3) == -1 && d.subtreeStart(3) == 1 && d.subtreeStart(2) == 2);
    CHECK((d.childrenOf(3) == std::vector<int>{1, 2}) && (d.childrenOf(-1) == std::vector<int>{0, 3}));
    CHECK((compositeAt(d, 10, 10) == red) && (compositeAt(d, 50, 50) == blue) && (compositeAt(d, 80, 10) == white));

    // Groupe masqué : son contenu disparaît ; un enfant masqué n'est pas « affiché »
    d.layer(3).visible = false;
    CHECK((compositeAt(d, 10, 10) == white) && !d.shown(1));
    d.layer(3).visible = true;
    // Opacité du groupe en passe-transmission : mélange avec ce qui est dessous
    d.layer(3).opacity = 128;
    CHECK((compositeAt(d, 10, 10) == Rgba8{255, 127, 127, 255}));
    // Mode Produit : le groupe isolé est fusionné comme un seul calque
    d.layer(3).opacity = 255;
    d.layer(3).blend = BlendMode::Multiply;
    CHECK((compositeAt(d, 10, 10) == red) && (compositeAt(d, 80, 10) == white));
    // Masque de groupe
    d.layer(3).blend = BlendMode::PassThrough;
    d.layer(3).mask = maskFromSelection(Mask::rect(100, 100, {0, 0, 20, 100}), true);
    CHECK((compositeAt(d, 10, 10) == red) && (compositeAt(d, 30, 10) == white));
    // Le groupe se déplace avec tout son contenu (et son masque lié)
    d.moveLayerBy(3, 5, 0);
    CHECK(d.layer(1).x == 5 && d.layer(2).x == 5 && d.layer(3).mask->x == 5 && (compositeAt(d, 22, 10) == red));
    d.moveLayerBy(3, -5, 0);
    d.layer(3).mask.reset();

    // Ordre : « bleu » descend sous « rouge », puis sort du groupe par le bas, puis y revient
    CHECK(d.stepLayer(2, -1) && names(d) == "fond -bleu -rouge G/ " && d.active() == 1);
    CHECK(d.stepLayer(1, -1) && names(d) == "fond bleu -rouge G/ " && d.active() == 1);
    CHECK(d.stepLayer(1, +1) && names(d) == "fond -rouge G/ bleu " && d.active() == 3); // passe au-dessus du groupe
    CHECK(d.moveLayerToEdge(3, false) && names(d) == "bleu fond -rouge G/ ");
    CHECK(d.moveSubtree(0, 1, 1) == 1 && names(d) == "fond -bleu -rouge G/ "); // dans le groupe
    CHECK(d.moveSubtree(1, 0, 3) == -1 && d.validTree()); // profondeur impossible : refusé
    // Masque vectoriel d'un groupe : il découpe tout le contenu du groupe (passe-transmission ou isolé)
    {
        Document m = d;
        m.layer(3).vmask.emplace().path = img::rectShape(0, 0, 20, 100);
        CHECK((compositeAt(m, 10, 10) == red) && (compositeAt(m, 30, 10) == white) && (compositeAt(m, 50, 50) == white));
        m.layer(3).blend = BlendMode::Normal;
        CHECK((compositeAt(m, 10, 10) == red) && (compositeAt(m, 30, 10) == white));
        m.layer(3).vmask->inverted = true;
        CHECK((compositeAt(m, 10, 10) == white) && (compositeAt(m, 50, 50) == blue));
    }
    // Plusieurs blocs glissés ensemble (panneau Calques) : l'un sur l'autre, dans leur ordre, à la place visée
    {
        Document m = d;
        CHECK(m.moveBlocks({0, 2}, 4, 0) && names(m) == "-bleu G/ fond rouge " && m.validTree());
        CHECK(m.moveBlocks({2, 3}, 0, 0) && names(m) == "fond rouge -bleu G/ ");
        CHECK(m.moveBlocks({0, 1}, 3, 1) && names(m) == "-bleu -fond -rouge G/ "); // en haut du groupe
        CHECK(!m.moveBlocks({3}, 2, 0) && !m.moveBlocks({0, 1}, 0, 1) && names(m) == "-bleu -fond -rouge G/ "); // dans son bloc ; rien ne change
        m.setActive(1);
        CHECK(m.moveBlocks({1, 2}, 4, 0) && names(m) == "-bleu G/ fond rouge " && m.layer(m.active()).name == "fond");
    }

    // Le groupe se déplace d'un bloc
    CHECK(d.stepLayer(3, -1) && names(d) == "-bleu -rouge G/ fond " && d.active() == 2);
    CHECK(d.stepLayer(2, +1) && names(d) == "fond -bleu -rouge G/ ");

    // Dupliquer un groupe copie son contenu ; le supprimer l'emporte
    CHECK(d.duplicateLayer(3) == 6 && names(d) == "fond -bleu -rouge G/ -bleu -rouge G/ ");
    CHECK(d.removeLayer(6) && names(d) == "fond -bleu -rouge G/ ");

    // Grouper et dissocier
    CHECK(d.groupLayers(1, 1, "H") == 2 && names(d) == "fond --bleu -H/ -rouge G/ " && d.validTree());
    CHECK(d.ungroup(2) && names(d) == "fond -bleu -rouge G/ ");
    CHECK(d.groupLayers(0, 0, "Bas") == 1 && names(d) == "-fond Bas/ -bleu -rouge G/ ");
    CHECK(d.groupLayers(3, 4, "Mauvais") == -1 && d.groupLayers(1, 2, "Mauvais") == -1); // blocs coupés ou pas frères : refusé
    CHECK(d.validTree() && names(d) == "-fond Bas/ -bleu -rouge G/ ");
    CHECK(d.ungroup(1) && names(d) == "fond -bleu -rouge G/ ");

    // Fusionner : un calque ne fusionne qu'avec un calque frère ; un groupe devient un calque
    CHECK(!d.canMergeDown(1) && d.canMergeDown(2) && d.canMergeDown(3));
    const std::vector<uint8_t> before = [&] {
        std::vector<uint8_t> px(100 * 100 * 4);
        d.composite(d.bounds(), px.data(), 400);
        return px;
    }();
    d.layer(3).opacity = 200;
    std::vector<uint8_t> faded(100 * 100 * 4), merged(100 * 100 * 4);
    d.composite(d.bounds(), faded.data(), 400);
    CHECK(d.mergeDown(3) && names(d) == "fond G " && !d.isGroup(1) && d.layer(1).opacity == 200);
    d.composite(d.bounds(), merged.data(), 400);
    int worst = 0;
    for (size_t k = 0; k < merged.size(); ++k) worst = std::max(worst, std::abs(merged[k] - faded[k]));
    CHECK(worst <= 1 && before != faded);

    // Plusieurs calques sélectionnés : ils sont rassemblés sous le plus haut, puis groupés
    {
        Document m(10, 10);
        for (const char* n : {"a", "b", "c", "d"}) m.addLayer(n);
        m.setActive(0);
        m.groupLayers(1, 1, "G"); // a -b G/ c d
        m.setActive(3);           // c
        m.setLayerSelected(0, true);
        m.setLayerSelected(1, true); // b, dans G
        CHECK((m.selectedLayers() == std::vector<int>{0, 1, 3}) && (m.selectedBlocks() == std::vector<int>{0, 1, 3}));
        // b sort de G (qui reste, vide) ; a, b et c entrent dans H, au niveau de c
        CHECK(m.groupSelected("H") == 4 && names(m) == "G/ -a -b -c H/ d " && m.validTree());
        CHECK((m.selectedLayers() == std::vector<int>{4}));
        // Un groupe sélectionné emporte son contenu : ses enfants sélectionnés ne comptent pas à part
        m.setActive(4);
        m.setLayerSelected(1, true);
        CHECK((m.selectedBlocks() == std::vector<int>{4}));
        // Un nouveau calque ne garde que lui sélectionné
        m.addLayer("e");
        CHECK(m.selectedLayers().size() == 1);
    }

    // Fichier : groupes, état ouvert et profondeurs reviennent
    Document g(50, 50);
    g.addLayer("a");
    g.addGroup("G");
    g.layer(1).expanded = false;
    g.layer(1).blend = BlendMode::Screen;
    g.setActive(0);
    g.groupLayers(0, 0, "H");
    const std::vector<uint8_t> file = encodeDocument(g);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), back, error) && names(back) == names(g));
    CHECK(!back.layer(2).expanded && back.layer(2).blend == BlendMode::Screen && back.layer(1).blend == BlendMode::PassThrough);
    // Imbrication invalide dans un fichier : refusée
    Document bad(10, 10);
    bad.addLayer("x");
    std::vector<Layer> layers = bad.layers();
    layers[0].depth = 2;
    bad.restore(layers, 0, {}, false);
    const std::vector<uint8_t> badFile = encodeDocument(bad);
    CHECK(!decodeDocument(badFile.data(), badFile.size(), back, error) && !error.empty());
    // L'historique répare une pile invalide en la mettant à plat
    bad.restore(layers, 0);
    CHECK(bad.validTree() && bad.depth(0) == 0);
}

static void testHistoryLimit()
{
    Document d(10, 10);
    d.addLayer("a");
    History h;
    CHECK(h.limit() == 50);
    h.reset(d, "Ouvrir");
    for (int i = 0; i < 60; ++i) h.push(d, "état " + std::to_string(i));
    CHECK(h.count() == 50 && h.index() == 49 && h.label(49) == "état 59" && h.label(0) == "état 10");
    // Une limite plus basse abandonne les plus anciens, jamais l'état courant
    h.jumpTo(45, d);
    h.setLimit(10);
    CHECK(h.count() == 10 && h.index() == 5 && h.label(5) == "état 55" && h.label(9) == "état 59");
    h.setLimit(0);
    CHECK(h.count() >= 1 && h.label(h.index()) == "état 55");
}

static void testBackground()
{
    const Rgba8 red{255, 0, 0, 255}, white{255, 255, 255, 255}, blue{0, 0, 255, 255};
    Document d(20, 10);
    d.addLayer("dessous");
    d.layer(0).pixels.fillRect({0, 0, 10, 10}, red);
    d.addLayer("dessus");
    // L'arrière-plan d'après un calque : en bas, transparence remplie, verrouillé en position et transparence
    d.layer(1).opacity = 100;
    CHECK(makeBackground(d, 1, blue) && d.hasBackground() && d.layer(0).name == "dessus" && d.active() == 0);
    CHECK(d.layer(0).opacity == 255 && (d.layer(0).pixelAt(15, 5) == blue));
    CHECK(d.layer(0).transparencyLocked() && d.layer(0).positionLocked() && !d.layer(0).pixelsLocked());
    CHECK(!makeBackground(d, 1, blue)); // un seul arrière-plan
    // Rien ne passe sous l'arrière-plan, et il ne bouge pas, ni n'entre dans un groupe
    CHECK(!d.stepLayer(1, -1) && !d.stepLayer(0, +1) && d.moveSubtree(1, 0, 0) < 0 && d.groupLayers(0, 0, "G") < 0);
    CHECK(d.validTree() && d.layer(0).background);
    // Sa copie est un calque ordinaire
    CHECK(d.duplicateLayer(0) == 1 && !d.layer(1).background);
    d.removeLayer(1);
    // Le fichier garde l'arrière-plan
    const std::vector<uint8_t> file = encodeDocument(d);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), back, error) && back.hasBackground() && !back.layer(1).background);
    // Aplatir : un arrière-plan blanc là où l'image était transparente
    Document f(10, 10);
    f.addLayer("a");
    f.layer(0).pixels.fillRect({0, 0, 5, 10}, Rgba8{0, 0, 128, 128});
    f.flatten("Arrière-plan");
    CHECK(f.hasBackground() && (f.layer(0).pixelAt(8, 5) == white));
    CHECK((f.layer(0).pixelAt(2, 5) == Rgba8{127, 127, 255, 255}));
}

static void testSelectModify()
{
    const Mask rect = Mask::rect(50, 50, {10, 10, 10, 10});
    // Dilater de 2 : deux pixels de plus de chaque côté, coins arrondis
    const Mask big = expandSelection(rect, 2, false);
    CHECK((big.bounds() == Rect{8, 8, 14, 14}));
    CHECK(big.at(8, 15) == 255 && big.at(7, 15) == 0);
    CHECK(big.at(8, 8) > 0 && big.at(8, 8) < 128);
    // Contracter de 2
    const Mask small = contractSelection(rect, 2, false);
    CHECK((small.bounds() == Rect{12, 12, 6, 6}));
    CHECK(small.at(12, 15) == 255);
    // Tout le document : sans « limites de la zone de travail » rien ne bouge ; avec, le bord est retiré
    const Mask all = Mask::all(50, 50);
    CHECK(contractSelection(all, 5, false) == all);
    const Mask inner = contractSelection(all, 5, true);
    CHECK(inner.at(2, 25) == 0 && inner.at(25, 25) == 255 && inner.at(5, 25) == 255);
    // Cadre de 4 : 63, 127, 191, 255 | 255, 191, 127, 63 de part et d'autre du bord (mesures de Photoshop)
    const Mask band = borderSelection(rect, 4);
    const int expect[8] = {64, 128, 191, 255, 255, 191, 128, 64};
    bool bandOk = true;
    for (int i = 0; i < 8; ++i) bandOk = bandOk && std::abs(band.at(6 + i, 15) - expect[i]) <= 1;
    CHECK(bandOk);
    CHECK(band.at(15, 15) == 0 && band.at(5, 15) == 0);
    // Lisser : une poussière isolée disparaît, le rectangle reste
    Mask speck = rect;
    speck.combine(Mask::rect(50, 50, {40, 40, 1, 1}), Mask::Op::Add);
    const Mask smooth = smoothSelection(speck, 2, false);
    CHECK(smooth.at(40, 40) == 0 && smooth.at(15, 15) == 255);
    // Contour progressif : bord adouci, centre plein ; tout le document reste entier
    const Mask soft = featherSelection(Mask::rect(50, 50, {10, 10, 30, 30}), 3, false);
    CHECK(soft.at(25, 25) > 250 && soft.at(10, 25) > 100 && soft.at(10, 25) < 200 && soft.at(5, 25) < 20);
    CHECK(featherSelection(all, 3, false) == all);
    CHECK(featherSelection(all, 3, true).at(0, 25) < 200);

    // Etendre et Généraliser : moitié gauche rouge, droite bleue, un carré rouge isolé dans le bleu
    std::vector<uint8_t> img(50 * 50 * 4);
    for (int y = 0; y < 50; ++y)
        for (int x = 0; x < 50; ++x) {
            const bool red = x < 25 || (x >= 40 && y >= 40);
            uint8_t* p = img.data() + (y * 50 + x) * 4;
            p[0] = red ? 250 : 0;
            p[2] = red ? 0 : 250;
            p[1] = static_cast<uint8_t>(x % 3); // un peu de bruit, dans la tolérance
            p[3] = 255;
        }
    const Mask seed = Mask::rect(50, 50, {5, 5, 3, 3});
    const Mask grown = growSelection(seed, img.data(), 50 * 4, 8, true);
    CHECK((grown.bounds() == Rect{0, 0, 25, 50}));
    const Mask similar = growSelection(seed, img.data(), 50 * 4, 8, false);
    CHECK(similar.at(45, 45) == 255 && similar.at(30, 10) == 0 && similar.at(10, 40) == 255);
    // Tolérance 0 : seulement la couleur exacte (le bruit de la couche verte arrête la progression)
    const Mask exact = growSelection(Mask::rect(50, 50, {6, 5, 1, 3}), img.data(), 50 * 4, 0, true);
    CHECK(exact.at(6, 40) == 255 && exact.at(7, 20) == 0 && exact.at(20, 20) == 0);
}

static void testWandRegion()
{
    // 4 colonnes de 10 px : rouge opaque, rouge à 30 % (même couleur, autre alpha), transparent, transparent
    std::vector<uint8_t> img(40 * 10 * 4, 0);
    for (int y = 0; y < 10; ++y)
        for (int x = 0; x < 20; ++x) {
            uint8_t* p = img.data() + (y * 40 + x) * 4;
            const uint8_t a = x < 10 ? 255 : 77;
            p[0] = a; // prémultiplié
            p[3] = a;
        }
    // L'alpha compte à part : le rouge à 30 % n'est pas pris depuis le rouge opaque
    const Mask red = wandRegion(img.data(), 40, 10, 40 * 4, 2, 2, 32, true, false);
    CHECK((red.bounds() == Rect{0, 0, 10, 10}));
    // Le pot de peinture (règle de PhotoCraft) : l'alpha ne compte pas, le rouge à 30 % est pris avec le rouge
    CHECK((bucketRegion(img.data(), 40, 10, 40 * 4, 2, 2, 32, true, false).bounds() == Rect{0, 0, 20, 10}));
    // ... sauf avec les pixels transparents verrouillés : l'alpha compte
    CHECK((bucketRegion(img.data(), 40, 10, 40 * 4, 2, 2, 32, true, false, true).bounds() == Rect{0, 0, 10, 10}));
    // Un clic sur le transparent ne prend que le transparent
    CHECK((bucketRegion(img.data(), 40, 10, 40 * 4, 30, 5, 255, true, false).bounds() == Rect{20, 0, 20, 10}));
    // Ecart des demi-paires (mesuré sur Photoshop) : (110, 100, 90) est à 20 de (100, 100, 100), pas à 10
    {
        uint8_t two[8] = {100, 100, 100, 255, 110, 100, 90, 255};
        CHECK(bucketRegion(two, 2, 1, 8, 0, 0, 15, true, false).at(1, 0) == 0);
        CHECK(bucketRegion(two, 2, 1, 8, 0, 0, 20, true, false).at(1, 0) == 255);
        CHECK(wandRegion(two, 2, 1, 8, 0, 0, 10, true, false).at(1, 0) == 255); // la baguette : plus grande couche
    }
    // Deux pixels transparents se valent, quelle que soit leur couleur cachée
    img[(5 * 40 + 35) * 4 + 1] = 200; // vert caché, alpha 0 (impossible en prémultiplié, mais toléré)
    const Mask clear = wandRegion(img.data(), 40, 10, 40 * 4, 30, 5, 0, true, false);
    CHECK((clear.bounds() == Rect{20, 0, 20, 10}));
    // Limité à la sélection en cours (soustraire, intersection) : la région ne la quitte pas
    const Mask within = Mask::rect(40, 10, {0, 0, 5, 10});
    CHECK((wandRegion(img.data(), 40, 10, 40 * 4, 2, 2, 32, true, false, nullptr, &within).bounds() == Rect{0, 0, 5, 10}));
    CHECK(wandRegion(img.data(), 40, 10, 40 * 4, 7, 2, 32, true, false, nullptr, &within).empty()); // clic hors de la sélection
    CHECK((wandRegion(img.data(), 40, 10, 40 * 4, 7, 2, 32, false, false, nullptr, &within).bounds() == Rect{0, 0, 10, 10})); // non contigu
}

static void testPencilAndBlock()
{
    // Crayon de 3 px : un carré de 3 × 3 centré sur le pixel, sans demi-teinte
    Plane layer;
    BrushSettings b;
    b.size = 3;
    b.aliased = true;
    b.hardness = 0.1f; // ignorée par le crayon
    b.flow = 0.2f;     // ignoré aussi
    BrushStroke pencil(layer, b, {255, 0, 0, 255}, false, {0, 0, 40, 40});
    pencil.begin(10.3f, 10.7f, 1);
    int painted = 0, partial = 0;
    for (int y = 0; y < 40; ++y)
        for (int x = 0; x < 40; ++x) {
            const uint8_t a = layer.pixels.pixel(x, y).a;
            painted += a == 255;
            partial += a != 0 && a != 255;
        }
    CHECK(painted == 9 && partial == 0 && layer.pixels.pixel(9, 9).a == 255 && layer.pixels.pixel(11, 11).a == 255);
    // 2 px : centré sur un coin, un carré de 2 × 2
    Plane two;
    b.size = 2;
    BrushStroke even(two, b, {255, 0, 0, 255}, false, {0, 0, 40, 40});
    even.begin(10.3f, 10.7f, 1);
    CHECK(two.pixels.pixel(9, 10).a == 255 && two.pixels.pixel(10, 11).a == 255 && two.pixels.pixel(11, 10).a == 0 && two.pixels.pixel(9, 9).a == 0);

    // Gomme Pavé : carré de 16 px du 7/16e avant le point aux 9/16e après, opacité ignorée
    Plane full;
    full.pixels.fillRect({0, 0, 60, 60}, {0, 0, 255, 255});
    BrushSettings block;
    block.square = true;
    block.size = 16;
    block.opacity = 0.3f;
    block.pressureSize = false;
    BrushStroke eraser(full, block, {0, 0, 0, 255}, true, {0, 0, 60, 60});
    eraser.begin(20.2f, 20.2f, 0.5f);
    CHECK(full.pixels.pixel(13, 13).a == 0 && full.pixels.pixel(28, 28).a == 0);
    CHECK(full.pixels.pixel(12, 20).a == 255 && full.pixels.pixel(29, 20).a == 255);
}

static void testAdjustments()
{
    using K = Adjustment::Kind;
    const auto run = [](Adjustment a, Rgba8 c) { return adjustColor(a, c); };
    Adjustment a;
    a.kind = K::Invert;
    CHECK((run(a, {10, 200, 255, 255}) == Rgba8{245, 55, 0, 255}));
    // Isohélie à 3 niveaux : 0, 127, 255
    a.kind = K::Posterize;
    a.levels = 3;
    CHECK(run(a, {40, 128, 250, 255}).r == 0 && run(a, {40, 128, 250, 255}).g == 127 && run(a, {40, 128, 250, 255}).b == 255);
    // Seuil 128 sur la luminosité 30/59/11
    a.kind = K::Threshold;
    a.threshold = 128;
    CHECK(run(a, {255, 0, 0, 255}).r == 0 && run(a, {0, 255, 0, 255}).r == 255);
    // Luminosité/Contraste moderne : noir et blanc fixes, 0 neutre, le contraste garde 0,5
    CHECK(modernBrightness(0, 80) == 0 && std::abs(modernBrightness(1, 80) - 1) < 1e-5f && modernBrightness(0.3f, 0) == 0.3f);
    CHECK(modernBrightness(0.3f, 50) > 0.38f && modernBrightness(0.3f, -50) < 0.25f);
    CHECK(std::abs(modernContrast(0.5f, 60) - 0.5f) < 1e-5f && modernContrast(0.75f, 60) > 0.8f);
    a.kind = K::BrightnessContrast;
    a.brightness = 0;
    a.contrast = 0;
    CHECK((run(a, {12, 128, 240, 255}) == Rgba8{12, 128, 240, 255}));
    // Ancienne version : +40 de luminosité avec +30 de contraste porte 128 à 185 (Photoshop 27.11)
    a.legacy = true;
    a.brightness = 40;
    a.contrast = 30;
    CHECK(std::abs(run(a, {128, 128, 128, 255}).r - 185) <= 1);
    // Teinte/Saturation : Teinte +40, Saturation +25, Luminosité -10 fait de (240, 160, 30) (173, 243, 0)
    a = {};
    a.kind = K::HueSaturation;
    a.hue = 40;
    a.saturation = 25;
    a.lightness = -10;
    const Rgba8 hs = run(a, {240, 160, 30, 255});
    CHECK(std::abs(hs.r - 173) <= 1 && std::abs(hs.g - 243) <= 1 && hs.b <= 1);
    // Global -50 avec Rouges -50 : un quart de la saturation du rouge, (159, 95, 95)
    a = {};
    a.kind = K::HueSaturation;
    a.saturation = -50;
    a.ranges[0].saturation = -50;
    const Rgba8 red = run(a, {255, 0, 0, 255});
    CHECK(std::abs(red.r - 159) <= 1 && std::abs(red.g - 95) <= 1 && std::abs(red.b - 95) <= 1);
    CHECK((run(a, {0, 0, 255, 255}) == run(Adjustment{.kind = K::HueSaturation, .saturation = -50}, {0, 0, 255, 255})));
    // Désaturation : la luminosité TSL
    a = {};
    a.kind = K::Desaturate;
    CHECK((run(a, {255, 0, 0, 255}) == Rgba8{128, 128, 128, 255}));
    // Exposition +1 : plus clair, noir fixe
    a = {};
    a.kind = K::Exposure;
    a.exposure = 1;
    CHECK(run(a, {0, 100, 255, 255}).r == 0 && run(a, {0, 100, 255, 255}).g > 125);

    // Niveaux : entrée 44..214, chaque étape arrondie au niveau entier (45, 46, 47, 48 → 2, 3, 5, 6)
    LevelsChannel lv;
    lv.inBlack = 44 / 255.0f;
    lv.inWhite = 214 / 255.0f;
    CHECK(levelsLevel(lv, 45) == 2 && levelsLevel(lv, 46) == 3 && levelsLevel(lv, 47) == 5 && levelsLevel(lv, 48) == 6);
    CHECK(levelsLevel({}, 77) == 77 && levelsGamma(0.5f, 1) == 0.5f && levelsGamma(0.5f, 2) > 0.65f);
    a = {};
    a.kind = K::Levels;
    a.levelsChannels[2].outWhite = 128 / 255.0f; // bleu à moitié, puis le composite inchangé
    CHECK((run(a, {255, 255, 255, 255}) == Rgba8{255, 255, 128, 255}));
    // Courbes : Rouge 0,0 128,64 255,255 puis composite 0,0 128,200 255,255 (mesuré dans Photoshop) :
    // le rouge 192 donne 217, 128 donne 114 et 64 donne 37
    a = {};
    a.kind = K::Curves;
    a.curveChannels[0] = {{0, 0}, {128 / 255.0f, 64 / 255.0f}, {1, 1}};
    a.curveMaster = {{0, 0}, {128 / 255.0f, 200 / 255.0f}, {1, 1}};
    CHECK(std::abs(run(a, {192, 0, 0, 255}).r - 217) <= 1 && std::abs(run(a, {128, 0, 0, 255}).r - 114) <= 1 &&
          std::abs(run(a, {64, 0, 0, 255}).r - 37) <= 1);
    CHECK(curveSamples({})[100] == 100 / 255.0f);

    // Balance des couleurs (mesures de Photoshop reprises de PhotoCraft) : tons moyens rouge +50 sans
    // préserver la luminosité ; tons foncés rouge et bleu +50 en la préservant n'assombrissent que le vert
    {
        std::array<std::array<float, 3>, 3> t{};
        t[1][0] = 50;
        const int ramp[] = {0, 64, 128, 192, 255}, want[] = {0, 96, 156, 209, 255};
        for (int i = 0; i < 5; ++i) CHECK(std::abs(std::lround(colorBalanceChannel(t, false, 0, ramp[i] / 255.0f) * 255) - want[i]) <= 1);
        t = {};
        t[0] = {50, 0, 50};
        CHECK(std::lround(colorBalanceChannel(t, true, 0, 128 / 255.0f) * 255) == 128);
        CHECK(std::abs(std::lround(colorBalanceChannel(t, true, 1, 128 / 255.0f) * 255) - 97) <= 1);
    }
    // Filtre photo réchauffant (85), densité 40 %, luminosité préservée (mesures de Photoshop)
    a = {};
    a.kind = K::PhotoFilter;
    a.density = 0.4f;
    const auto near = [](Rgba8 x, Rgba8 y) { return std::abs(x.r - y.r) <= 1 && std::abs(x.g - y.g) <= 1 && std::abs(x.b - y.b) <= 1; };
    CHECK(near(run(a, {255, 0, 0, 255}), {239, 7, 7, 255}));
    CHECK(near(run(a, {0, 0, 255, 255}), {46, 0, 130, 255}));
    CHECK(near(run(a, {128, 128, 128, 255}), {140, 124, 116, 255}));
    CHECK(near(run(a, {255, 255, 255, 255}), {255, 255, 255, 255}));
    // Noir et blanc : réglages par défaut, puis teinte comme le mode Couleur (mesures de Photoshop)
    {
        const float red[3] = {1, 0, 0}, yellow[3] = {1, 1, 0};
        CHECK(std::abs(blackWhiteGray(red, a.bwWeights) - 0.4f) < 1e-6f && std::abs(blackWhiteGray(yellow, a.bwWeights) - 0.6f) < 1e-6f);
    }
    a = {};
    a.kind = K::BlackWhite;
    a.bwTint = true;
    // Écart de 2,5 niveaux au plus, comme les tests de PhotoCraft sur ces mesures
    const auto near3 = [](Rgba8 x, Rgba8 y) { return std::abs(x.r - y.r) <= 2 && std::abs(x.g - y.g) <= 2 && std::abs(x.b - y.b) <= 2; };
    CHECK(near3(run(a, {120, 120, 120, 255}), {133, 119, 87, 255}));
    a.tintColor = {1, 0, 0};
    CHECK(near3(run(a, {120, 120, 120, 255}), {255, 64, 64, 255}));
    // Mélangeur de couches : sortie rouge = 50 % rouge + 50 % vert ; monochrome
    a = {};
    a.kind = K::ChannelMixer;
    a.mixer[0] = {0.5f, 0.5f, 0, 0};
    CHECK((run(a, {200, 100, 30, 255}) == Rgba8{150, 100, 30, 255}));
    a.monochrome = true;
    CHECK((run(a, {200, 100, 30, 255}) == Rgba8{150, 150, 150, 255}));
    // Courbe de transfert de dégradé : noir → blanc donne la luminosité 0,3 R + 0,59 V + 0,11 B ; Inverser ;
    // un dégradé rouge → jaune ; Simuler trame à ±1 niveau au plus
    a = {};
    a.kind = K::GradientMap;
    CHECK((run(a, {200, 100, 0, 255}) == Rgba8{119, 119, 119, 255}));
    a.reverse = true;
    CHECK((run(a, {200, 100, 0, 255}) == Rgba8{136, 136, 136, 255}));
    a.reverse = false;
    a.gradientStops = {{0, {1, 0, 0}}, {1, {1, 1, 0}}};
    CHECK((run(a, {255, 255, 255, 255}) == Rgba8{255, 255, 0, 255}) && (run(a, {0, 0, 0, 255}) == Rgba8{255, 0, 0, 255}));
    // Correction sélective (règle mesurée par PhotoCraft) : Neutres Cyan +50 en absolu assombrit le rouge
    // d'un gris 64 de 32 niveaux ; en relatif, un blanc pur ne change pas
    a = {};
    a.kind = K::SelectiveColor;
    a.relative = false;
    a.selective[7] = {50, 0, 0, 0};
    CHECK(std::abs(run(a, {64, 64, 64, 255}).r - 32) <= 1 && run(a, {64, 64, 64, 255}).g == 64);
    a.relative = true;
    a.selective[6] = {0, 0, 0, 100};
    CHECK((run(a, {255, 255, 255, 255}) == Rgba8{255, 255, 255, 255}));
    a.relative = false;
    CHECK(run(a, {255, 255, 255, 255}).r < 200);

    // Bornes et noir de la Correction sélective, mesurés par PhotoCraft dans Photoshop (à 1,5 niveau près)
    {
        struct Case {
            bool relative;
            int range;
            std::array<float, 4> inks;
            Rgba8 from, to;
        };
        const Case cases[] = {{false, 7, {100, 0, 0, 0}, {128, 143, 16, 255}, {64, 143, 16, 255}},
                              {false, 7, {-100, 0, 0, 0}, {128, 0, 0, 255}, {191, 0, 0, 255}},
                              {false, 7, {25, 0, 0, 0}, {64, 128, 64, 255}, {16, 128, 64, 255}},
                              {false, 7, {50, 0, 0, 50}, {128, 143, 16, 255}, {64, 79, 8, 255}},
                              {false, 0, {100, 0, 0, 0}, {128, 0, 0, 255}, {64, 0, 0, 255}},
                              {true, 7, {100, 0, 0, 0}, {80, 112, 0, 255}, {45, 112, 0, 255}},
                              {true, 0, {0, -100, 0, -100}, {128, 0, 0, 255}, {192, 128, 128, 255}}};
        for (const Case& c : cases) {
            a = {};
            a.kind = K::SelectiveColor;
            a.relative = c.relative;
            a.selective[static_cast<size_t>(c.range)] = c.inks;
            CHECK(near(run(a, c.from), c.to));
        }
    }
    // Exposition : les tons les plus foncés (relevés de PhotoCraft dans Photoshop)
    {
        const auto exposed = [&](float exposure, float offset, float gamma, int v) {
            Adjustment e;
            e.kind = K::Exposure;
            e.exposure = exposure;
            e.offset = offset;
            e.gamma = gamma;
            const uint8_t u = static_cast<uint8_t>(v);
            return static_cast<int>(run(e, {u, u, u, 255}).r);
        };
        const int dark[] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 4}; // −5 IL
        for (int v = 0; v < 24; ++v) CHECK(exposed(-5, 0, 1, v) == dark[v]);
        const int half[] = {0, 1, 1, 1, 1, 1, 1, 2, 2, 2, 3, 3, 3, 4, 4, 5, 5, 6}; // gamma 0,5, depuis 22
        for (int v = 0; v < 18; ++v) CHECK(exposed(0, 0, 0.5f, 22 + v) == half[v]);
        CHECK(exposed(0, 0.1f, 1, 0) == 90 && exposed(0, 0, 1, 1) == 1 && exposed(0, 0, 1, 254) == 254);
    }

    // Correspondance de couleurs : une table .cube 2³ qui inverse ; tétraédrique et trilinéaire donnent le négatif
    {
        const std::string cube = "TITLE \"negatif\"\n# commentaire\nLUT_3D_SIZE 2\n1 1 1\n0 1 1\n1 0 1\n0 0 1\n1 1 0\n0 1 0\n1 0 0\n0 0 0\n";
        std::string why;
        const auto lut = img::parseCube(cube, &why);
        CHECK(lut && lut->size == 2);
        a = {};
        a.kind = K::ColorLookup;
        a.lut = std::make_shared<const std::vector<float>>(lut->data);
        a.lutSize = lut->size;
        CHECK((run(a, {200, 100, 30, 255}) == Rgba8{55, 155, 225, 255}));
        a.tetrahedral = false;
        CHECK((run(a, {200, 100, 30, 255}) == Rgba8{55, 155, 225, 255}));
        CHECK(!img::parseCube("LUT_3D_SIZE 2\n0 0 0\n", &why) && !why.empty());
        CHECK(!img::parseCube("LUT_1D_SIZE 4\n0 0 0\n0 0 0\n0 0 0\n0 0 0\n"));
    }
    // Remplacement de couleur : le rouge choisi tourne de 120° (vert), une couleur loin de la tolérance reste
    a = {};
    a.kind = K::ReplaceColor;
    a.replaceColor = {1, 0, 0};
    a.hue = 120;
    CHECK((run(a, {255, 0, 0, 255}) == Rgba8{0, 255, 0, 255}));
    CHECK((run(a, {0, 0, 255, 255}) == Rgba8{0, 0, 255, 255}));
    const Rgba8 partial = run(a, {235, 0, 0, 255}); // 20 niveaux d'écart sur 41 : à moitié
    CHECK(partial.g > 80 && partial.g < 160 && partial.r > 80);
    // Lab D50 : aller-retour
    {
        const float c[3] = {0.8f, 0.3f, 0.1f};
        const auto lab = img::srgbToLab(c);
        const auto back = img::labToSrgb(lab.data());
        CHECK(std::abs(back[0] - c[0]) < 1e-3f && std::abs(back[1] - c[1]) < 1e-3f && std::abs(back[2] - c[2]) < 1e-3f);
        const float white[3] = {1, 1, 1};
        CHECK(std::abs(img::srgbToLab(white)[0] - 100) < 0.05f && std::abs(img::srgbToLab(white)[1]) < 0.05f);
    }
    // Correspondance de la couleur : la cible prend la moyenne de la source ; Neutraliser retire la dominante
    {
        img::Plane target, source;
        target.pixels.fillRect({0, 0, 8, 8}, {200, 120, 80, 255});
        source.pixels.fillRect({0, 0, 8, 8}, {80, 120, 200, 255});
        const img::Rect doc{0, 0, 8, 8};
        const auto ts = img::labStats(target, doc, nullptr), ss = img::labStats(source, doc, nullptr);
        CHECK(ts && ss);
        img::matchColor(target, doc, *ts, ss, {}, img::Mask());
        const Rgba8 m = target.pixels.pixel(3, 3);
        CHECK(std::abs(m.r - 80) <= 1 && std::abs(m.g - 120) <= 1 && std::abs(m.b - 200) <= 1);
        img::Plane cast;
        cast.pixels.fillRect({0, 0, 8, 8}, {200, 120, 80, 255});
        const auto cs = img::labStats(cast, doc, nullptr);
        img::MatchColor neutral;
        neutral.neutralize = true;
        img::matchColor(cast, doc, *cs, std::nullopt, neutral, img::Mask());
        const Rgba8 n = cast.pixels.pixel(3, 3);
        CHECK(std::abs(n.r - n.g) <= 2 && std::abs(n.g - n.b) <= 2);
    }

    // Vibrance : sans effet sur un gris ; augmente la saturation d'une couleur terne ; Saturation -100 donne un gris
    a = {};
    a.kind = K::Vibrance;
    a.vibrance = 100;
    CHECK((run(a, {128, 128, 128, 255}) == Rgba8{128, 128, 128, 255}));
    const Rgba8 dull = run(a, {100, 120, 160, 255});
    CHECK(dull.b - dull.r > 60);
    a.vibrance = 0;
    a.vibranceSaturation = -100;
    const Rgba8 grey = run(a, {100, 120, 160, 255});
    CHECK(grey.r == grey.g && grey.g == grey.b);

    // Sur un calque : la sélection dose, la transparence reste
    Plane layer;
    layer.pixels.fillRect({0, 0, 20, 10}, {200, 100, 0, 255});
    layer.pixels.fillRect({0, 9, 20, 1}, {100, 50, 0, 128});
    Adjustment inv;
    inv.kind = K::Invert;
    const Mask half = Mask::rect(20, 10, {0, 0, 10, 10});
    CHECK(!applyAdjustment(layer, {0, 0, 20, 10}, inv, half).empty());
    CHECK((layer.pixels.pixel(2, 2) == Rgba8{55, 155, 255, 255}) && (layer.pixels.pixel(15, 2) == Rgba8{200, 100, 0, 255}));
    CHECK(layer.pixels.pixel(2, 9).a == 128);
    // Masque : fond gris inversé sans sélection, rendu concret avec
    Plane mask;
    mask.pixels.setFillValue({255, 255, 255, 255});
    applyAdjustment(mask, {0, 0, 20, 10}, inv, Mask());
    CHECK(mask.pixels.fillValue().r == 0 && mask.pixels.allocatedTiles() == 0);
    applyAdjustment(mask, {0, 0, 20, 10}, inv, half);
    CHECK(mask.pixels.pixel(2, 2).r == 255 && mask.pixels.pixel(15, 2).r == 0);

    // Egaliser : deux niveaux deviennent noir et blanc
    Plane eq;
    eq.pixels.fillRect({0, 0, 10, 10}, {100, 100, 100, 255});
    eq.pixels.fillRect({0, 0, 5, 10}, {50, 50, 50, 255});
    CHECK(!equalize(eq, {0, 0, 10, 10}, Mask(), true).empty());
    CHECK(eq.pixels.pixel(1, 1).r == 0 && eq.pixels.pixel(8, 1).r == 255);
}

// Les trois autres méthodes du Virage HDR sur le document d'essai de PhotoCraft (relevés de Photoshop, à 3 niveaux)
static void testHdrMethods()
{
    const int w = 512, h = 256;
    const int patches[8] = {0, 16, 48, 80, 128, 176, 224, 255};
    const int colours[8][3] = {{60, 20, 20}, {20, 60, 20}, {40, 40, 90}, {120, 60, 30}, {200, 60, 60}, {60, 200, 60}, {220, 200, 120}, {230, 180, 200}};
    std::vector<std::array<float, 4>> doc(static_cast<size_t>(w) * h);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const int grey = y < 64 ? x / 2 : y < 128 ? patches[x / 64] : x < 256 ? 40 : 200;
            auto& q = doc[static_cast<size_t>(y) * w + static_cast<size_t>(x)];
            for (size_t c = 0; c < 3; ++c) q[c] = static_cast<float>(y < 192 ? grey : colours[x / 64][c]) / 255.0f;
            q[3] = 1;
        }
    const auto toned = [&](img::HdrToning::Method m, float exposure, float gamma) {
        img::HdrToning p;
        p.method = m;
        p.exposure = exposure;
        p.gamma = gamma;
        auto px = doc;
        img::hdrToningPixels(px, w, h, p);
        return px;
    };
    const auto nearLevel = [](float v, int level) { return std::abs(v * 255 - static_cast<float>(level)) <= 3; };
    using M = img::HdrToning::Method;
    const auto gamma = toned(M::ExposureGamma, 1, 2), same = toned(M::ExposureGamma, 0, 1), compressed = toned(M::HighlightCompression, 0, 1),
               equalized = toned(M::EqualizeHistogram, 0, 1);
    const auto patch = [&](const auto& px, int i) { return px[static_cast<size_t>(96) * w + static_cast<size_t>(i * 64 + 32)][0]; };
    CHECK(nearLevel(patch(gamma, 4), 120) && nearLevel(patch(gamma, 5), 225) && nearLevel(patch(gamma, 3), 44));
    CHECK(nearLevel(patch(compressed, 7), 188) && nearLevel(patch(compressed, 6), 175) && nearLevel(patch(compressed, 4), 117) && nearLevel(patch(compressed, 1), 16));
    const auto& red = compressed[static_cast<size_t>(224) * w + 4 * 64 + 32];
    CHECK(nearLevel(red[0], 188) && nearLevel(red[1], 56) && nearLevel(red[2], 56));
    const int want[8] = {0, 7, 52, 95, 158, 202, 236, 255};
    for (int i = 0; i < 8; ++i) CHECK(nearLevel(patch(equalized, i), want[i]) && std::abs(patch(same, i) - patch(doc, i)) < 1e-4f);
    // Une image unie n'a rien à étaler
    std::vector<std::array<float, 4>> flat(64, {0.35f, 0.35f, 0.35f, 1});
    const auto before = flat;
    img::HdrToning p;
    p.method = M::EqualizeHistogram;
    img::hdrToningPixels(flat, 8, 8, p);
    CHECK(flat == before);
}

// Tons foncés/Tons clairs : résultats de Photoshop 25.4 (niveaux 16 bits sur 32768) repris des tests de PhotoCraft
static void testShadowsHighlights()
{
    using img::ShadowsHighlights;
    const auto probe = [](float bg, std::array<float, 3> px, const ShadowsHighlights& p) {
        const int w = 121, h = 121;
        std::vector<std::array<float, 4>> im(static_cast<size_t>(w) * h, {bg, bg, bg, 1});
        im[60 * w + 60] = {px[0], px[1], px[2], 1};
        img::shadowsHighlightsPixels(im, w, h, p);
        return im[60 * w + 60];
    };
    const auto off = [](const std::array<float, 4>& got, std::array<int, 3> want) {
        float m = 0;
        for (int c = 0; c < 3; ++c) m = std::max(m, std::abs(got[c] - want[c] / 32768.0f) * 255);
        return m;
    };
    // Gris relevés par les tons foncés par défaut (35 %, Ton 50 %, Rayon 30 px ; Couleur 0)
    ShadowsHighlights grey;
    grey.color = 0;
    grey.blackClip = grey.whiteClip = 0;
    const float vs[4] = {0.125f, 0.25f, 0.5f, 0.749969f};
    const int onBlack[4] = {11389, 19422, 28451, 31931}, onGrey[4] = {5211, 9909, 18229, 25700};
    for (int i = 0; i < 4; ++i) {
        CHECK(off(probe(0, {vs[i], vs[i], vs[i]}, grey), {onBlack[i], onBlack[i], onBlack[i]}) < 2);
        CHECK(off(probe(0.5f, {vs[i], vs[i], vs[i]}, grey), {onGrey[i], onGrey[i], onGrey[i]}) < 2);
    }
    // Couleurs : Couleur +20, Rayon 10 px
    ShadowsHighlights colour;
    colour.shadowRadius = 10;
    colour.blackClip = colour.whiteClip = 0;
    const auto lv = [](std::array<int, 3> v) { return std::array<float, 3>{v[0] / 32768.0f, v[1] / 32768.0f, v[2] / 32768.0f}; };
    CHECK(off(probe(0, lv({3277, 1638, 0}), colour), {8235, 5202, 2170}) < 2);
    CHECK(off(probe(0, lv({8192, 6554, 4915}), colour), {19350, 16514, 13676}) < 2);
    CHECK(off(probe(4915 / 32768.0f, lv({4915, 3277, 1638}), colour), {10124, 7424, 4723}) < 2);
    // Un bord franc fuit peu (Quantité 100 %, Ton 100 %, Rayon 10 px ; 0,1 | 0,9)
    {
        const int w = 200, h = 24;
        const float a = 3277 / 32768.0f, b = 29491 / 32768.0f;
        std::vector<std::array<float, 4>> im(static_cast<size_t>(w) * h);
        for (size_t i = 0; i < im.size(); ++i) {
            const float v = static_cast<int>(i % w) < 100 ? a : b;
            im[i] = {v, v, v, 1};
        }
        ShadowsHighlights edge;
        edge.shadowAmount = 100;
        edge.shadowTone = 100;
        edge.shadowRadius = 10;
        edge.color = 0;
        edge.blackClip = edge.whiteClip = 0;
        img::shadowsHighlightsPixels(im, w, h, edge);
        const std::pair<int, int> want[] = {{92, 16370}, {98, 14439}, {99, 12146}, {100, 30891}, {101, 30403}, {102, 30146}, {108, 29979}};
        for (const auto& [x, v] : want) CHECK(std::abs(im[12 * w + x][0] * 32768 - v) / 32768 * 255 < 6);
    }
    // Virage HDR (tests de PhotoCraft) : une rampe reste croissante et va jusqu'au blanc ; une courbe inversée
    // inverse les tons
    {
        const int w = 40, h = 10;
        std::vector<std::array<float, 4>> ramp(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const float v = 0.05f + 0.9f * x / (w - 1);
                ramp[static_cast<size_t>(y) * w + x] = {v, v, v, 1};
            }
        auto strong = ramp;
        img::HdrToning p;
        p.strength = 2;
        p.detail = 0;
        p.saturation = 0;
        img::hdrToningPixels(strong, w, h, p);
        bool rising = true;
        for (int x = 1; x < w; ++x) rising = rising && strong[5 * w + x][0] >= strong[5 * w + x - 1][0] - 1e-4f;
        CHECK(rising && strong[5 * w + w - 1][0] > 0.95f);
        auto flipped = ramp;
        p.strength = 0;
        p.curve = {{0, 1}, {1, 0}};
        img::hdrToningPixels(flipped, w, h, p);
        CHECK(flipped[5 * w][0] > flipped[5 * w + w - 1][0]);
        // Tons clairs (PhotoCraft #14724) : l'ordre des tons reste, même avec l'exposition poussée ; −100 assombrit le
        // blanc ; Tons foncés ne change rien
        std::vector<std::array<float, 4>> grey(256 * 4);
        for (size_t i = 0; i < grey.size(); ++i) grey[i] = {(i % 256) / 255.0f, (i % 256) / 255.0f, (i % 256) / 255.0f, 1};
        const auto run = [&](float exposure, float highlight, float shadow) {
            auto px = grey;
            img::HdrToning q;
            q.exposure = exposure;
            q.highlight = highlight;
            q.shadow = shadow;
            img::hdrToningPixels(px, 256, 4, q);
            return px;
        };
        for (const float exposure : {0.0f, 1.0f, 3.0f})
            for (const float highlight : {-100.0f, -50.0f, 0.0f, 50.0f, 100.0f}) {
                const auto r = run(exposure, highlight, 0);
                bool order = true;
                for (int x = 1; x < 256; ++x) order = order && std::lround(r[256 + x][0] * 255) >= std::lround(r[256 + x - 1][0] * 255);
                CHECK(order);
            }
        CHECK(run(0, -100, 0)[256 + 255][0] < run(0, 0, 0)[256 + 255][0]);
        CHECK(run(0, 0, 100) == run(0, 0, 0) && run(1, 0, -100) == run(1, 0, 0));
    }
    testHdrMethods();

    // Sur un calque : le réglage par défaut éclaircit un gris foncé, la sélection le limite
    img::Plane layer;
    layer.pixels.fillRect({0, 0, 64, 64}, {40, 40, 40, 255});
    const img::Rect doc{0, 0, 64, 64};
    ShadowsHighlights plain;
    plain.blackClip = plain.whiteClip = 0; // sans écrêtage, qui étirerait le contraste d'un résultat presque uni
    img::shadowsHighlights(layer, doc, plain, img::Mask::rect(64, 64, {0, 0, 32, 64}));
    CHECK(layer.pixels.pixel(5, 5).r > 40 && layer.pixels.pixel(50, 5).r == 40);
}

// Calques de réglage : appliqués à ce qui est dessous, dosés par le masque et l'opacité ; enfermés dans un groupe
// isolé ; fusionnés vers le bas ; enregistrés dans le format natif
static void testAdjustmentLayers()
{
    using img::Adjustment;
    img::Document d(8, 4);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 8, 4}, {200, 100, 0, 255});
    const int a = d.addLayer("Négatif 1");
    d.layer(a).adjustment = std::make_shared<const Adjustment>(Adjustment{.kind = Adjustment::Kind::Invert});
    img::LayerMask mask(255);
    mask.pixels.fillRect({4, 0, 4, 4}, {0, 0, 0, 255}); // la moitié droite masquée
    d.layer(a).mask = mask;
    std::vector<uint8_t> out(8 * 4 * 4);
    d.composite(d.bounds(), out.data(), 8 * 4);
    const auto px = [&out](int x, int y) { return img::Rgba8{out[(y * 8 + x) * 4], out[(y * 8 + x) * 4 + 1], out[(y * 8 + x) * 4 + 2], out[(y * 8 + x) * 4 + 3]}; };
    CHECK((px(1, 1) == img::Rgba8{55, 155, 255, 255}) && (px(6, 1) == img::Rgba8{200, 100, 0, 255}));
    // Opacité 50 % : à mi-chemin
    d.layer(a).opacity = 128;
    d.composite(d.bounds(), out.data(), 8 * 4);
    CHECK(std::abs(px(1, 1).r - 128) <= 1 && std::abs(px(1, 1).b - 128) <= 1);
    d.layer(a).opacity = 255;
    // Format natif : le réglage revient
    {
        const auto bytes = img::encodeDocument(d);
        img::Document back(1, 1);
        std::string error;
        CHECK(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        CHECK(back.layer(1).adjustment && back.layer(1).adjustment->kind == Adjustment::Kind::Invert);
        Adjustment curves{.kind = Adjustment::Kind::Curves};
        curves.curveChannels[1] = {{0, 0}, {0.5f, 0.8f}, {1, 1}};
        curves.gradientStops = {{0, {1, 0, 0}}, {1, {0, 0, 1}}};
        const auto enc = img::encodeAdjustment(curves);
        const auto dec = img::decodeAdjustment(enc.data(), enc.size());
        CHECK(dec && dec->kind == Adjustment::Kind::Curves && dec->curveChannels[1].size() == 3 && dec->gradientStops[1].second[2] == 1);
        CHECK(!img::decodeAdjustment(enc.data(), enc.size() / 2));
        CHECK(dec->lutName.empty());
        // Nom du fichier .cube : à la fin, absent des fichiers plus anciens
        Adjustment lookup{.kind = Adjustment::Kind::ColorLookup};
        lookup.lutName = "Film.cube";
        auto withName = img::encodeAdjustment(lookup);
        const auto named = img::decodeAdjustment(withName.data(), withName.size());
        CHECK(named && named->lutName == "Film.cube");
        // Tel qu'une version précédente l'écrivait : sans le nom, ni la fin du dégradé (12 octets), ni le crayon (4)
        withName.resize(withName.size() - 4 - 9 - 12 - 4);
        const auto old = img::decodeAdjustment(withName.data(), withName.size());
        CHECK(old && old->kind == Adjustment::Kind::ColorLookup && old->lutName.empty());
    }
    // Fusionner avec le calque inférieur : le réglage passe dans les pixels, masque compris
    CHECK(d.canMergeDown(a) && d.mergeDown(a));
    CHECK(d.layerCount() == 1 && (d.layer(0).pixels.pixel(1, 1) == img::Rgba8{55, 155, 255, 255}) &&
          (d.layer(0).pixels.pixel(6, 1) == img::Rgba8{200, 100, 0, 255}));
    // Dans un groupe isolé (mode Normal), le réglage ne touche que le contenu du groupe
    img::Document g(4, 4);
    g.addLayer("Fond");
    g.layer(0).pixels.fillRect({0, 0, 4, 4}, {200, 100, 0, 255});
    const int grp = g.addGroup("Groupe 1");
    g.layer(grp).blend = img::BlendMode::Normal;
    g.setActive(grp);
    const int inner = g.addLayer("Réglage");
    g.layer(inner).adjustment = std::make_shared<const Adjustment>(Adjustment{.kind = Adjustment::Kind::Invert});
    std::vector<uint8_t> o2(4 * 4 * 4);
    g.composite(g.bounds(), o2.data(), 4 * 4);
    CHECK(o2[0] == 200 && o2[1] == 100); // le fond n'est pas touché
}

// Calques de remplissage : couleur unie dosée par le masque ; dégradé linéaire vertical de Photoshop (90°) ;
// cadre « Aligner sur le calque » ; fichier natif ; fusion vers le bas
static void testFillTransparency()
{
    // Premier plan vers transparent : la couleur partout, l'opacité de 1 à 0, prémultipliée
    GradientPreset g;
    g.colors = {{0, GradientPreset::Source::Foreground, {}}, {1, GradientPreset::Source::Foreground, {}}};
    g.opacity = {{0.0f, 1.0f}, {1.0f, 0.0f}};
    FillContent f;
    setFillGradient(f, g, {1, 0, 0}, {0, 0, 1});
    f.angle = 0;
    uint8_t row[400];
    renderFillRow(f, {0, 0, 100, 10}, 0, 5, 100, row);
    CHECK(row[0] == 255 && row[3] == 255 && row[2] == 0);
    CHECK(std::abs(row[50 * 4 + 3] - 128) <= 2 && row[50 * 4] == row[50 * 4 + 3] && row[99 * 4 + 3] <= 3);
    const std::vector<uint8_t> bytes = encodeFill(f);
    const auto back = decodeFill(bytes.data(), bytes.size());
    CHECK(back && back->opacity == f.opacity && back->stops == f.stops);
    // Tout opaque : pas d'arrêts de transparence gardés
    g.opacity = {{0.0f, 1.0f}, {1.0f, 1.0f}};
    setFillGradient(f, g, {1, 0, 0}, {0, 0, 1});
    CHECK(f.opacity.empty());
}

static void testFillLayers()
{
    img::Document d(10, 10);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 10, 10}, {255, 255, 255, 255});
    const int f = d.addLayer("Couleur 1");
    d.layer(f).fill = std::make_shared<const img::FillContent>(img::FillContent{.color = {1, 0, 0}});
    img::LayerMask mask(255);
    mask.pixels.fillRect({5, 0, 5, 10}, {0, 0, 0, 255});
    d.layer(f).mask = mask;
    std::vector<uint8_t> out(10 * 10 * 4);
    d.composite(d.bounds(), out.data(), 40);
    CHECK(out[(2 * 10 + 2) * 4] == 255 && out[(2 * 10 + 2) * 4 + 1] == 0 && out[(2 * 10 + 7) * 4 + 1] == 255);
    // Dégradé noir → blanc à 90° : noir en bas, blanc en haut, une rampe régulière
    img::FillContent g{.kind = img::FillContent::Kind::Gradient, .stops = {{0, {0, 0, 0}}, {1, {1, 1, 1}}}};
    const img::Rect frame{0, 0, 10, 10};
    CHECK(std::abs(img::fillGradientPosition(g, frame, 5.5f, 9.5f) - 0.1f) < 1e-3f && img::fillGradientPosition(g, frame, 5.5f, 0.5f) == 1.0f);
    float last = 2;
    for (int y = 0; y < 10; ++y) {
        const float t = img::fillGradientPosition(g, frame, 5.5f, y + 0.5f);
        CHECK(t < last);
        last = t;
    }
    // Radial : 0 au centre ; réfléchi : symétrique ; inversé
    g.style = img::GradientType::Radial;
    CHECK(img::fillGradientPosition(g, frame, 5, 5) < 0.01f);
    g.style = img::GradientType::Reflected;
    CHECK(std::abs(img::fillGradientPosition(g, frame, 5.5f, 2.5f) - img::fillGradientPosition(g, frame, 5.5f, 8.5f)) < 1e-3f);
    g.style = img::GradientType::Linear;
    g.reverse = true;
    CHECK(std::abs(img::fillGradientPosition(g, frame, 5.5f, 9.5f) - 0.9f) < 1e-3f);
    // Aligner sur le calque : le cadre est la zone que montre un masque qui cache le reste
    img::Layer aligned;
    aligned.fill = std::make_shared<const img::FillContent>(g);
    img::LayerMask hide(0);
    hide.pixels.fillRect({2, 3, 4, 5}, {255, 255, 255, 255});
    aligned.mask = hide;
    CHECK((img::fillFrame(aligned, {0, 0, 10, 10}) == img::Rect{2, 3, 4, 5}));
    // et celle du tracé d'un masque vectoriel, seul ou avec le masque
    aligned.vmask.emplace().path = img::rectShape(4, 1, 5, 6);
    CHECK((img::fillFrame(aligned, {0, 0, 10, 10}) == img::Rect{4, 3, 2, 4}));
    aligned.mask.reset();
    CHECK((img::fillFrame(aligned, {0, 0, 10, 10}) == img::Rect{4, 1, 5, 6}));
    // Dégradé écarté du centre de son cadre (les PSD le disent) : un quart de la hauteur plus bas
    {
        img::FillContent moved{.kind = img::FillContent::Kind::Gradient, .stops = {{0, {0, 0, 0}}, {1, {1, 1, 1}}}};
        const float centre = img::fillGradientPosition(moved, frame, 5.5f, 5.5f);
        moved.offsetY = 0.2f;
        CHECK(std::abs(img::fillGradientPosition(moved, frame, 5.5f, 7.5f) - centre) < 1e-3f);
    }
    // Fichier natif
    d.layer(f).fill = std::make_shared<const img::FillContent>(g);
    {
        const auto bytes = img::encodeDocument(d);
        img::Document back(1, 1);
        std::string error;
        CHECK(img::decodeDocument(bytes.data(), bytes.size(), back, error));
        CHECK(back.layer(1).fill && back.layer(1).fill->kind == img::FillContent::Kind::Gradient && back.layer(1).fill->reverse &&
              back.layer(1).fill->stops.size() == 2);
    }
    // Fusion vers le bas : le dégradé devient des pixels, masque compris
    std::vector<uint8_t> before(10 * 10 * 4);
    d.composite(d.bounds(), before.data(), 40);
    CHECK(d.canMergeDown(f) && d.mergeDown(f));
    CHECK(d.layerCount() == 1);
    std::vector<uint8_t> after(10 * 10 * 4);
    d.composite(d.bounds(), after.data(), 40);
    CHECK(before == after);
}

// Masques d'écrêtage : le calque écrêté ne se voit que dans la forme de la base ; un réglage écrêté ne touche
// que la base ; l'opacité de la base vaut pour tout le groupe ; Annuler libère les calques au-dessus
// Groupe écrêté en passe-transmission : son réglage agit sur la base (PhotoCraft #12612) ; calque écrêté : mêmes
// options qu'un calque non écrêté (#24130), Couches, effets fondus sur la base
static void testClippedGroups()
{
    const auto build = [](BlendMode mode, uint8_t opacity, bool hole) {
        Document d(4, 2);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {102, 102, 102, 255});
        const int base = d.addLayer("base");
        d.layer(base).pixels.fillRect({0, 0, 2, 2}, {204, 51, 51, 255});
        int top = d.addLayer("négatif");
        const int bottom = top;
        d.layer(top).adjustment = std::make_shared<const Adjustment>(Adjustment{.kind = Adjustment::Kind::Invert});
        if (hole) {
            top = d.addLayer("trou");
            d.layer(top).pixels.fillRect({0, 0, 1, 2}, {0, 0, 255, 255});
            d.layer(top).advanced.knockout = 2;
            d.layer(top).fillOpacity = 0;
        }
        const int g = d.groupLayers(bottom, top, "Groupe 1");
        d.layer(g).clipped = true;
        d.layer(g).blend = mode;
        d.layer(g).opacity = opacity;
        std::vector<Rgba8> px(8);
        d.composite(d.bounds(), reinterpret_cast<uint8_t*>(px.data()), 16);
        return px;
    };
    const Rgba8 red{204, 51, 51, 255}, inverted{51, 204, 204, 255}, grey{102, 102, 102, 255};
    auto px = build(BlendMode::PassThrough, 255, false);
    CHECK(near(px[0], inverted) && near(px[3], grey));
    px = build(BlendMode::PassThrough, 128, false);
    CHECK(near(px[0], Rgba8{127, 128, 128, 255}));
    px = build(BlendMode::Normal, 255, false); // isolé : rien dessous à inverser
    CHECK(near(px[0], red));
    px = build(BlendMode::PassThrough, 255, true); // un masquage dans le groupe laisse voir la base
    CHECK(near(px[0], red) && near(px[1], inverted));

    // Le même calque, écrêté ou non, sur une base opaque
    const auto same = [](const std::function<void(Layer&)>& set) {
        Rgba8 out[2];
        for (int clip = 0; clip < 2; ++clip) {
            Document d(40, 40);
            d.addLayer("base");
            d.layer(0).pixels.fillRect(d.bounds(), {20, 20, 25, 255});
            const int i = d.addLayer("calque");
            d.layer(i).pixels.fillRect({10, 10, 20, 20}, {39, 0, 39, 77});
            set(d.layer(i));
            d.layer(i).clipped = clip;
            d.composite({12, 12, 1, 1}, reinterpret_cast<uint8_t*>(&out[clip]), 4);
        }
        return near(out[0], out[1]);
    };
    for (BlendMode mode : {BlendMode::ColorDodge, BlendMode::HardMix, BlendMode::Difference})
        for (bool masked : {false, true})
            CHECK(same([&](Layer& l) {
                l.blend = mode;
                l.opacity = 135;
                l.fillOpacity = 128;
                l.advanced.transparencyShapes = false;
                if (masked) l.mask = LayerMask(179);
            }));
    CHECK(same([](Layer& l) { l.advanced.excluded = 1; })); // Couches : le rouge reste celui de dessous
    CHECK(same([](Layer& l) {
        Effect e = defaultEffect(FxKind::ColorOverlay);
        e.color = {1, 1, 1};
        e.blend = BlendMode::Screen;
        e.opacity = 0.5f;
        l.blend = BlendMode::Multiply;
        l.style = std::make_shared<const LayerStyle>(LayerStyle{true, {e}});
    }));
}

// Une sélection faite des pixels eux-mêmes les efface et les soulève entiers ; l'Atténuer d'un mode de fusion reste
// dans la sélection de l'opération (PhotoCraft 2f9dda7b01, 8f9ddc2f90, 68764e0f26, 95d7ce1afb)
static void testSelectionCoverage()
{
    Document d(8, 1);
    d.addLayer("Doux");
    const uint8_t alphas[8] = {0, 40, 128, 200, 255, 255, 128, 64};
    const uint8_t chosen[8] = {0, 40, 128, 200, 255, 100, 60, 255};
    std::vector<uint8_t> px(8 * 4);
    for (int x = 0; x < 8; ++x) px[static_cast<size_t>(x) * 4] = px[static_cast<size_t>(x) * 4 + 3] = alphas[x]; // rouge
    Layer& l = d.layer(0);
    l.pixels.writeRect({0, 0, 8, 1}, px.data(), 32);
    const Mask sel = Mask::fromBytes(8, 1, chosen, 8);
    const LiftedPixels cut = liftSelection(l, sel, false, std::nullopt, d.bounds());
    Layer rest = l;
    clearPixels(rest, d.bounds(), sel, true);
    const int left[8] = {0, 0, 0, 0, 0, 155, 68, 0};
    for (int x = 0; x < 8; ++x) {
        CHECK(rest.pixelAt(x, 0).a == left[x] && rest.pixelAt(x, 0).r == left[x]);
        uint8_t piece[4], under[4];
        cut.lifted.pixels.readRect({x, 0, 1, 1}, piece, 4);
        cut.rest.pixels.readRect({x, 0, 1, 1}, under, 4);
        CHECK(piece[3] == alphas[x] - left[x] && piece[0] == piece[3] && under[3] == left[x]);
    }

    // Atténuer en Produit : gris moyen inchangé hors de la sélection, à moitié à demi sélectionné
    Layer before;
    fillColor(before, {0, 0, 8, 1}, {128, 128, 128, 255}, {}, {});
    Layer after = before;
    const uint8_t halfSel[8] = {0, 0, 128, 255, 255, 255, 0, 0};
    fillColor(after, {3, 0, 4, 1}, {64, 64, 64, 255}, {}, {}); // 6 : changé hors de la sélection
    Layer out;
    fadePixels(out, before, after, 255, BlendMode::Multiply, Mask::fromBytes(8, 1, halfSel, 8));
    CHECK(out.pixelAt(0, 0).r == 128 && out.pixelAt(7, 0).r == 128);
    CHECK(std::abs(out.pixelAt(2, 0).r - 96) <= 1);
    CHECK(std::abs(out.pixelAt(4, 0).r - 32) <= 1 && std::abs(out.pixelAt(6, 0).r - 32) <= 1);
    fadePixels(out, before, after, 255, BlendMode::Multiply);
    CHECK(std::abs(out.pixelAt(0, 0).r - 64) <= 1);
    // Fondu : chaque pixel entier, transparence comprise
    Layer clear, faint;
    fillColor(faint, {0, 0, 64, 1}, {255, 0, 0, 100}, {}, {});
    fadePixels(out, clear, faint, 128, BlendMode::Dissolve);
    int kept = 0;
    for (int x = 0; x < 64; ++x) {
        CHECK(out.pixelAt(x, 0).a == 0 || out.pixelAt(x, 0).a == 100);
        kept += out.pixelAt(x, 0).a == 100;
    }
    CHECK(kept > 16 && kept < 48);
}

// Masques d'écrêtage après un ajout, un déplacement ou une suppression (tableau #2203 de PhotoCraft) ;
// « B C* » : du bas vers le haut, * pour un calque écrêté
static void testClipGroupRules()
{
    const auto stack = [](const std::string& spec) {
        img::Document d(8, 8);
        std::istringstream in(spec);
        for (std::string w; in >> w;) {
            const bool clip = w.back() == '*';
            if (clip) w.pop_back();
            const int at = d.addLayer(w);
            d.layer(at).clipped = clip;
        }
        return d;
    };
    const auto shown = [](const img::Document& d) {
        std::string s;
        for (const img::Layer& l : d.layers()) s += (s.empty() ? "" : " ") + l.name + (l.clipped ? "*" : "");
        return s;
    };
    const auto at = [](const img::Document& d, const std::string& name) {
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).name == name) return i;
        return -1;
    };
    struct New { const char *spec, *active, *want; };
    for (const New& n : {New{"B C*", "B", "B N* C*"}, {"B C*", "C", "B C* N"}, {"B C1* C2*", "C1", "B C1* N* C2*"}, {"B U", "B", "B N U"}}) {
        img::Document d = stack(n.spec);
        d.setActive(at(d, n.active));
        d.addLayer("N");
        CHECK(shown(d) == n.want);
    }
    struct Step { const char *spec, *layer; int delta, times; const char* want; }; // delta ±2 : au bout de la pile
    for (const Step& m : {Step{"B C1* C2* U", "U", -1, 1, "B C1* U* C2*"}, {"B C1* C2* U", "U", -1, 2, "B U* C1* C2*"}, {"B C* U", "C", 1, 1, "B U C"},
                          {"B C1* C2*", "C1", 1, 1, "B C2* C1*"}, {"X B C*", "C", -1, 1, "X C B"}, {"B C1* C2*", "B", 1, 1, "C1 B* C2"},
                          {"B C1* C2* U", "U", -2, 1, "U B C1* C2*"}, {"B C1* C2* U", "C1", 2, 1, "B C2* U C1"}}) {
        img::Document d = stack(m.spec);
        for (int k = 0; k < m.times; ++k) {
            const int i = at(d, m.layer);
            CHECK(std::abs(m.delta) == 2 ? d.moveLayerToEdge(i, m.delta > 0) : d.stepLayer(i, m.delta));
        }
        CHECK(shown(d) == m.want);
    }
    img::Document d = stack("X B C1* C2*");
    CHECK(d.removeLayer(at(d, "B")) && shown(d) == "X C1 C2");
    d = stack("X B C1* C2*");
    CHECK(d.removeLayer(at(d, "C1")) && shown(d) == "X B C2*");
    // Dupliquer une base ne change rien aux calques écrêtés ni à la copie
    d = stack("B C*");
    CHECK(d.duplicateLayer(0) == 1 && shown(d) == "B B C*");
    // Associer : la base emmène ses calques écrêtés ; un calque écrêté pris sans sa base est libéré
    d = stack("X B C1* C2* U");
    d.setActive(at(d, "B"));
    CHECK(d.groupSelected("G") >= 0 && shown(d) == "X B C1* C2* G U" && d.depth(at(d, "C2")) == 1);
    d = stack("X B C1* C2* U");
    d.setActive(at(d, "C2"));
    CHECK(d.groupSelected("G") >= 0 && shown(d) == "X B C1* C2 G U");
}

static void testClipping()
{
    img::Document d(10, 4);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 10, 4}, {255, 255, 255, 255});
    const int base = d.addLayer("Base");
    d.layer(base).pixels.fillRect({0, 0, 5, 4}, {0, 0, 255, 255}); // moitié gauche bleue
    const int top = d.addLayer("Rouge");
    d.layer(top).pixels.fillRect({0, 0, 10, 4}, {255, 0, 0, 255});
    CHECK(!d.canClip(0) && d.canClip(top));
    CHECK(d.setClipped(top, true));
    std::vector<uint8_t> out(10 * 4 * 4);
    const auto px = [&out](int x) { return img::Rgba8{out[x * 4], out[x * 4 + 1], out[x * 4 + 2], out[x * 4 + 3]}; };
    d.composite(d.bounds(), out.data(), 40);
    CHECK((px(2) == img::Rgba8{255, 0, 0, 255}) && (px(7) == img::Rgba8{255, 255, 255, 255}));
    // Un réglage écrêté au-dessus : seulement dans la base
    const int adj = d.addLayer("Négatif");
    d.layer(adj).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
    CHECK(d.setClipped(adj, true));
    d.composite(d.bounds(), out.data(), 40);
    CHECK((px(2) == img::Rgba8{0, 255, 255, 255}) && (px(7) == img::Rgba8{255, 255, 255, 255}));
    // Opacité de la base à 0 : tout le groupe disparaît
    d.layer(base).opacity = 0;
    d.composite(d.bounds(), out.data(), 40);
    CHECK((px(2) == img::Rgba8{255, 255, 255, 255}));
    d.layer(base).opacity = 255;
    // Fichier natif
    {
        const auto bytes = img::encodeDocument(d);
        img::Document back(1, 1);
        std::string error;
        CHECK(img::decodeDocument(bytes.data(), bytes.size(), back, error) && back.layer(top).clipped && !back.layer(base).clipped);
    }
    // Annuler sur le premier calque écrêté : celui du dessus est libéré aussi
    CHECK(d.setClipped(top, false) && !d.layer(top).clipped && !d.layer(adj).clipped);
    d.composite(d.bounds(), out.data(), 40);
    CHECK((px(7) == img::Rgba8{0, 255, 255, 255}));
    // Un calque de réglage sert de base (règle de PhotoCraft) : les calques écrêtés se posent sur l'image réglée,
    // puis le masque du réglage dose le tout
    {
        img::Document e(10, 4);
        e.addLayer("Fond");
        e.layer(0).pixels.fillRect({0, 0, 10, 4}, {255, 255, 255, 255});
        const int inv = e.addLayer("Négatif");
        e.layer(inv).adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
        img::LayerMask m(255);
        m.pixels.fillRect({5, 0, 5, 4}, {0, 0, 0, 255}); // moitié droite masquée
        e.layer(inv).mask = m;
        const int red = e.addLayer("Rouge");
        e.layer(red).pixels.fillRect({0, 0, 3, 4}, {255, 0, 0, 255});
        e.layer(red).pixels.fillRect({6, 0, 4, 4}, {255, 0, 0, 255});
        CHECK(e.setClipped(red, true));
        e.composite(e.bounds(), out.data(), 40);
        // Gauche : rouge sur le négatif ; milieu : le négatif seul (noir) ; droite masquée : le fond, sans le rouge
        CHECK((px(1) == img::Rgba8{255, 0, 0, 255}) && (px(4) == img::Rgba8{0, 0, 0, 255}) && (px(8) == img::Rgba8{255, 255, 255, 255}));
        // Réglage masqué (œil) : ses calques écrêtés aussi
        e.layer(inv).visible = false;
        e.composite(e.bounds(), out.data(), 40);
        CHECK((px(1) == img::Rgba8{255, 255, 255, 255}));
    }
}

// Options de fusion avancées (règles de PhotoCraft) : couches, Fusion si (y compris un point séparé, mesure de
// Photoshop 9/21), calques écrêtés fusionnés un par un, fichier natif
static void testPointPickers()
{
    // Pipettes de Niveaux et de Courbes (règles de PhotoCraft)
    using img::Adjustment;
    using img::PointPicker;
    const std::array<float, 3> dark{0.2f, 0.3f, 0.4f}, cast{0.6f, 0.5f, 0.4f};
    const float luma = 0.6f * 0.2126f + 0.5f * 0.7152f + 0.4f * 0.0722f;
    {
        Adjustment a{.kind = Adjustment::Kind::Levels};
        img::levelsEyedropper(a, PointPicker::Black, dark);
        CHECK(std::abs(a.levelsChannels[0].inBlack - 0.2f) < 1e-6f && std::abs(a.levelsChannels[2].inBlack - 0.4f) < 1e-6f);
        CHECK(img::levelsLevel(a.levelsChannels[1], 76) == 0);
        img::levelsEyedropper(a, PointPicker::White, {0.9f, 0.8f, 0.7f});
        CHECK(std::abs(a.levelsChannels[0].inWhite - 0.9f) < 1e-6f && img::levelsLevel(a.levelsChannels[2], 179) == 255);
        Adjustment g{.kind = Adjustment::Kind::Levels};
        img::levelsEyedropper(g, PointPicker::Gray, cast);
        for (int c = 0; c < 3; ++c)
            CHECK(std::abs(img::levelsLevel(g.levelsChannels[static_cast<size_t>(c)], static_cast<int>(std::lround(cast[static_cast<size_t>(c)] * 255))) -
                           std::lround(luma * 255)) <= 2);
        CHECK(g.levelsMaster.isIdentity()); // la composite ne bouge pas
    }
    {
        Adjustment a{.kind = Adjustment::Kind::Curves};
        img::curvesEyedropper(a, PointPicker::Black, dark);
        CHECK(img::curveSamples(a.curveChannels[0])[51] < 0.01f && img::curveSamples(a.curveChannels[0])[255] > 0.99f);
        CHECK(img::curveSamples(a.curveChannels[2])[102] < 0.01f);
        Adjustment g{.kind = Adjustment::Kind::Curves};
        img::curvesEyedropper(g, PointPicker::Gray, cast);
        for (int c = 0; c < 3; ++c)
            CHECK(std::abs(img::curveSamples(g.curveChannels[static_cast<size_t>(c)])[static_cast<size_t>(std::lround(cast[static_cast<size_t>(c)] * 255))] - luma) < 0.01f);
        // Composite déjà courbée : les couches visent son inverse, pour que la sortie finale garde la luminance
        Adjustment m{.kind = Adjustment::Kind::Curves};
        m.curveMaster = {{0, 0}, {0.5f, 0.7f}, {1, 1}};
        img::curvesEyedropper(m, PointPicker::Gray, cast);
        const auto master = img::curveSamples(m.curveMaster);
        const float red = img::curveSamples(m.curveChannels[0])[153];
        CHECK(std::abs(master[static_cast<size_t>(std::lround(red * 255))] - luma) < 0.02f);
    }
}

static void testReplaceColorSamples()
{
    // Résultat de Photoshop (règle de PhotoCraft) : le déplacement qui mène une couleur sur une autre
    {
        const auto shift = img::replaceColorShift({1, 0, 0}, {0, 0, 1});
        CHECK(std::abs(shift[0] + 120) < 0.5f);
        const auto grey = img::replaceColorShift({0.8f, 0.2f, 0.2f}, {0.5f, 0.5f, 0.5f});
        CHECK(std::abs(grey[0]) < 1e-4f && std::abs(grey[1] + 100) < 1e-3f);
        img::Adjustment a{.kind = img::Adjustment::Kind::ReplaceColor};
        const std::array<float, 3> from{0.8f, 0.3f, 0.2f}, to{0.3f, 0.5f, 0.7f};
        a.replaceColor = from;
        std::tie(a.hue, a.saturation, a.lightness) = std::tuple(img::replaceColorShift(from, to)[0], img::replaceColorShift(from, to)[1], img::replaceColorShift(from, to)[2]);
        const img::Rgba8 o = img::adjustColor(a, {204, 77, 51, 255});
        CHECK(std::abs(o.r - 77) <= 2 && std::abs(o.g - 128) <= 2 && std::abs(o.b - 179) <= 2);
    }
    // Deux échantillons : le rouge et le bleu changent, le vert reste ; localisé, le bleu lointain ne bouge plus
    img::Plane p;
    p.pixels.fillRect({0, 0, 10, 1}, {255, 0, 0, 255});
    p.pixels.fillRect({10, 0, 10, 1}, {0, 255, 0, 255});
    p.pixels.fillRect({20, 0, 80, 1}, {0, 0, 255, 255});
    const img::Plane original = p;
    img::ColorRangeOptions o;
    const float red[3] = {1, 0, 0}, blue[3] = {0, 0, 1};
    o.range = img::LabRange::point(img::srgbToLab(red)).grow(img::srgbToLab(blue));
    o.at = {{2, 0}, {22, 0}};
    o.fuzziness = 10;
    img::replaceColorRange(p, {0, 0, 100, 1}, img::Mask{}, o, 180, 0, 0);
    CHECK(p.pixels.pixel(5, 0) != original.pixels.pixel(5, 0));
    CHECK(p.pixels.pixel(15, 0) == original.pixels.pixel(15, 0));
    CHECK(p.pixels.pixel(90, 0) != original.pixels.pixel(90, 0));
    p = original;
    o.localized = 30.0f;
    img::replaceColorRange(p, {0, 0, 100, 1}, img::Mask{}, o, 180, 0, 0);
    CHECK(p.pixels.pixel(25, 0) != original.pixels.pixel(25, 0));
    CHECK(p.pixels.pixel(90, 0) == original.pixels.pixel(90, 0));
}

static void testAutoBlackWhite()
{
    // Bouton Auto de Noir et blanc (recherche de PhotoCraft) : des gris seuls ou aucun pixel gardent les poids par
    // défaut ; deux couleurs que le mélange par défaut rend du même gris sont séparées
    const std::array<float, 6> defaults = img::Adjustment{}.bwWeights;
    CHECK(img::autoBlackWhite({{0.2f, 0.2f, 0.2f}, {0.7f, 0.7f, 0.7f}}) == defaults);
    CHECK(img::autoBlackWhite({}) == defaults);
    // Rouges et verts ont le même poids par défaut (40 %)
    const float red[3] = {0.8f, 0.2f, 0.2f}, blue[3] = {0.2f, 0.8f, 0.2f};
    CHECK(std::abs(img::blackWhiteGray(blue, defaults) - img::blackWhiteGray(red, defaults)) < 0.004f);
    std::vector<std::array<float, 3>> px;
    for (int i = 0; i < 50; ++i) {
        px.push_back({red[0], red[1], red[2]});
        px.push_back({blue[0], blue[1], blue[2]});
    }
    const auto w = img::autoBlackWhite(px);
    CHECK(w != defaults);
    CHECK(std::abs(img::blackWhiteGray(blue, w) - img::blackWhiteGray(red, w)) > 1.0f / 32);
    // Échantillonnage : au plus 65 536 pixels, chacun pris une fois
    const auto sample = img::autoBlackWhiteSample(200000, [](size_t i) { return std::array<float, 3>{static_cast<float>(i), 0, 0}; });
    CHECK(sample.size() == 50000); // une série de 4 pixels sur 200 000, comme PhotoCraft
    CHECK(img::autoBlackWhiteSample(10, [](size_t) { return std::array<float, 3>{}; }).size() == 10);
}

static void testPathAlignArrange()
{
    // Trois carrés : 0..10, 30..50 (décalé en y), 80..90
    const auto sq = [](double x, double y, double w) {
        Subpath s;
        s.closed = true;
        s.knots = {Knot::corner(x, y), Knot::corner(x + w, y), Knot::corner(x + w, y + w), Knot::corner(x, y + w)};
        return s;
    };
    Path p;
    p.subpaths = {sq(0, 0, 10), sq(30, 5, 20), sq(80, 20, 10)};
    // Bords supérieurs : tous à 0
    Path a = p;
    CHECK(alignSubpaths(a, {0, 1, 2}, PathAlign::Top));
    CHECK(subpathBounds(a.subpaths[1])[1] == 0 && subpathBounds(a.subpaths[2])[1] == 0);
    // Un seul composant : rien sans la zone de travail ; avec elle, centré
    a = p;
    CHECK(!alignSubpaths(a, {1}, PathAlign::HCenter));
    const std::array<double, 4> canvas{0, 0, 100, 100};
    CHECK(alignSubpaths(a, {1}, PathAlign::HCenter, &canvas));
    CHECK(std::abs(subpathBounds(a.subpaths[1])[0] - 40) < 1e-6);
    // Centres horizontaux répartis : 5, 40, 85 → 5, 45, 85
    a = p;
    CHECK(distributeSubpaths(a, {0, 1, 2}, PathAlign::HCenter));
    CHECK(std::abs(subpathBounds(a.subpaths[1])[0] - 35) < 1e-6);
    // Espacement horizontal : largeurs 10 + 20 + 10 sur 90 → espaces de 25
    a = p;
    CHECK(distributeSpacing(a, {0, 1, 2}, true));
    CHECK(std::abs(subpathBounds(a.subpaths[1])[0] - 35) < 1e-6);
    CHECK(!distributeSpacing(a, {0, 1}, true));
    // Disposition : le premier au premier plan, puis reculé d'un cran
    a = p;
    std::vector<size_t> at = arrangeSubpaths(a, {0}, 0);
    CHECK(at == std::vector<size_t>{2} && a.subpaths[2] == p.subpaths[0] && a.subpaths[0] == p.subpaths[1]);
    at = arrangeSubpaths(a, at, 2);
    CHECK(at == std::vector<size_t>{1} && a.subpaths[1] == p.subpaths[0]);
    at = arrangeSubpaths(a, at, 3);
    CHECK(at == std::vector<size_t>{0} && a == p);
    at = arrangeSubpaths(a, {0, 1}, 1);
    CHECK((at == std::vector<size_t>{1, 2}) && a.subpaths[0] == p.subpaths[2]);
}

static void testShapeStroke()
{
    // Carré 10..30 : contour de 2 px à l'intérieur, au centre, à l'extérieur
    const Path sq = rectShape(10, 10, 20, 20);
    ShapeStroke st;
    st.width = 2;
    const Rect r{0, 0, 40, 40};
    const auto at = [&](const std::vector<float>& c, int x, int y) { return c[static_cast<size_t>(y) * 40 + static_cast<size_t>(x)]; };
    std::vector<float> c = strokeCoverage(sq, st, r);
    CHECK(at(c, 10, 20) > 0.99f && at(c, 11, 20) > 0.99f && at(c, 12, 20) < 0.01f && at(c, 9, 20) < 0.01f);
    CHECK(at(c, 10, 10) > 0.99f && at(c, 20, 20) < 0.01f);
    st.align = StrokeAlign::Center;
    c = strokeCoverage(sq, st, r);
    CHECK(at(c, 9, 20) > 0.99f && at(c, 10, 20) > 0.99f && at(c, 11, 20) < 0.01f && at(c, 8, 20) < 0.01f);
    CHECK(at(c, 9, 9) > 0.99f); // angle en onglet : le coin extérieur est plein
    st.align = StrokeAlign::Outside;
    c = strokeCoverage(sq, st, r);
    CHECK(at(c, 8, 20) > 0.99f && at(c, 9, 20) > 0.99f && at(c, 10, 20) < 0.01f && at(c, 7, 20) < 0.01f);
    CHECK(at(c, 8, 8) > 0.99f);
    // Angles arrondis : le coin extérieur est rogné
    st.join = LineJoin::Round;
    c = strokeCoverage(sq, st, r);
    CHECK(at(c, 8, 8) < 0.5f && at(c, 8, 20) > 0.99f);
    st.join = LineJoin::Bevel;
    c = strokeCoverage(sq, st, r);
    CHECK(at(c, 8, 8) < 0.5f);
    // Tirets 4 × 2 de l'épaisseur au centre : 8 px de trait, 4 px d'espace le long du bord haut (de x = 10)
    st = ShapeStroke{};
    st.width = 2;
    st.align = StrokeAlign::Center;
    st.dashes = strokeDashes(1);
    c = strokeCoverage(sq, st, r);
    CHECK(at(c, 12, 10) > 0.99f && at(c, 19, 10) < 0.01f && at(c, 23, 10) > 0.99f);
    // Ligne ouverte : extrémités plates, carrées, rondes
    Path line;
    line.subpaths.push_back({false, {Knot::corner(10, 20), Knot::corner(30, 20)}});
    st = ShapeStroke{};
    st.width = 4;
    st.align = StrokeAlign::Center;
    c = strokeCoverage(line, st, r);
    CHECK(at(c, 10, 20) > 0.99f && at(c, 9, 20) < 0.01f && at(c, 20, 18) > 0.99f && at(c, 20, 22) < 0.01f);
    st.cap = LineCap::Square;
    c = strokeCoverage(line, st, r);
    CHECK(at(c, 8, 19) > 0.99f && at(c, 7, 19) < 0.01f);
    st.cap = LineCap::Round;
    c = strokeCoverage(line, st, r);
    CHECK(at(c, 9, 19) > 0.99f && at(c, 8, 17) < 0.01f && at(c, 8, 19) > 0.5f);
    // Intérieur d'un tracé ouvert : pas de côtés, le trait reste centré
    st.cap = LineCap::Butt;
    st.align = StrokeAlign::Inside;
    c = strokeCoverage(line, st, r);
    CHECK(at(c, 20, 18) > 0.99f && at(c, 20, 21) > 0.99f && at(c, 20, 22) < 0.01f);
    // Dans la fusion : fond rouge, contour bleu de 2 px à l'intérieur ; Fond à 0 laisse le contour seul
    Document d(40, 40);
    d.addLayer("Forme 1");
    Layer& l = d.layer(0);
    FillContent f;
    f.kind = FillContent::Kind::Solid;
    f.color = {1, 0, 0};
    l.fill = std::make_shared<const FillContent>(f);
    l.vmask = VectorMask{sq};
    l.shape = true;
    ShapeStroke blue;
    blue.width = 2;
    blue.color = {0, 0, 1};
    l.stroke = blue;
    CHECK((compositeAt(d, 10, 20) == Rgba8{0, 0, 255, 255}) && (compositeAt(d, 20, 20) == Rgba8{255, 0, 0, 255}) && compositeAt(d, 9, 20).a == 0);
    {
        // Contour Intérieur d'un calque de remplissage sans masque : il encadre le bord de la zone de travail (PhotoCraft #16209)
        Document fd(40, 40);
        fd.addLayer("Remplissage");
        FillContent red;
        red.kind = FillContent::Kind::Solid;
        red.color = {1, 0, 0};
        fd.layer(0).fill = std::make_shared<const FillContent>(red);
        Effect st = defaultEffect(FxKind::Stroke);
        st.color = {0, 0, 1};
        st.position = StrokePosition::Inside;
        fd.layer(0).style = std::make_shared<const LayerStyle>(LayerStyle{true, {st}});
        CHECK((compositeAt(fd, 0, 20) == Rgba8{0, 0, 255, 255}) && (compositeAt(fd, 2, 20) == Rgba8{0, 0, 255, 255}) && (compositeAt(fd, 39, 39) == Rgba8{0, 0, 255, 255}));
        CHECK((compositeAt(fd, 20, 20) == Rgba8{255, 0, 0, 255}) && (compositeAt(fd, 4, 20) == Rgba8{255, 0, 0, 255}));
    }
    l.fillOpacity = 0;
    CHECK((compositeAt(d, 10, 20) == Rgba8{0, 0, 255, 255}) && compositeAt(d, 20, 20).a == 0);
    l.fillOpacity = 255;
    // Enregistré et relu
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error) && back.layer(0).stroke && *back.layer(0).stroke == blue);
    // Pixellisé : le contour extérieur n'est pas coupé par la forme
    d.layer(0).stroke->align = StrokeAlign::Outside;
    rasterizeFill(d.layer(0), d.bounds());
    rasterizeShapeStroke(d.layer(0));
    CHECK(!d.layer(0).stroke && !d.layer(0).vmask);
    CHECK((compositeAt(d, 9, 20) == Rgba8{0, 0, 255, 255}) && (compositeAt(d, 20, 20) == Rgba8{255, 0, 0, 255}));
}

static void testCurvesPencil()
{
    // Une courbe en S passée au crayon garde ses sorties ; repassée en points, elle reste à un niveau près
    Adjustment a;
    a.kind = Adjustment::Kind::Curves;
    a.curveMaster = {{0, 0}, {0.25f, 0.15f}, {0.75f, 0.85f}, {1, 1}};
    const std::array<float, 256> before = curveSamples(a.curveMaster);
    setCurvesPencil(a, true);
    CHECK(a.curvePencil && a.curveMaster.size() == 256 && a.curveChannels[0].empty());
    const std::array<float, 256> drawn = curveOutputs(a.curveMaster, true);
    for (int k = 0; k < 256; ++k) CHECK(std::abs(drawn[k] - before[k]) < 1e-5f);
    // Segments droits entre les points d'une table partielle
    const std::array<float, 256> two = curveMapSamples({{0, 0.2f}, {1, 0.6f}});
    CHECK(std::abs(two[0] - 0.2f) < 1e-6f && std::abs(two[255] - 0.6f) < 1e-6f && std::abs(two[51] - 0.28f) < 1e-5f);
    // Lisser : une marche s'adoucit, les extrémités restent
    CurvePoints step(256);
    for (int k = 0; k < 256; ++k) step[k] = {k / 255.0f, k < 128 ? 0.0f : 1.0f};
    smoothCurveMap(step);
    CHECK(step[0].second == 0 && step[255].second == 1);
    CHECK(std::abs(step[127].second - 3 / 7.0f) < 1e-6f && std::abs(step[128].second - 4 / 7.0f) < 1e-6f);
    CHECK(step[124].second == 0 && step[131].second == 1);
    // Retour aux points
    setCurvesPencil(a, false);
    CHECK(!a.curvePencil && a.curveMaster.size() >= 2 && a.curveMaster.size() <= 16 && a.curveChannels[1].empty());
    const std::array<float, 256> back = curveSamples(a.curveMaster);
    for (int k = 0; k < 256; ++k) CHECK(std::abs(back[k] - before[k]) <= 1.5f / 255);
    // Appliqué : une table au crayon qui inverse
    Adjustment inv;
    inv.kind = Adjustment::Kind::Curves;
    inv.curvePencil = true;
    inv.curveMaster = {{0, 1}, {1, 0}};
    Plane px;
    px.pixels.fillRect({0, 0, 4, 1}, {200, 100, 0, 255});
    applyAdjustment(px, {0, 0, 4, 1}, inv, Mask());
    CHECK((px.pixels.pixel(0, 0) == Rgba8{55, 155, 255, 255}));
    // Enregistré et relu
    const auto bytes = encodeAdjustment(inv);
    const auto back2 = decodeAdjustment(bytes.data(), bytes.size());
    CHECK(back2 && back2->curvePencil && back2->curveMaster.size() == 2);
    // Teinte/Saturation : « Redéfinir » et le global gardent chacun leur jeu, enregistré avec le réglage
    Adjustment hs;
    hs.kind = Adjustment::Kind::HueSaturation;
    setColorize(hs, true);
    CHECK(hs.saturation == 25 && !hs.hueHidden);
    setColorize(hs, false);
    CHECK(hs.saturation == 0 && hs.hueHidden);
    hs.hue = -40;
    setColorize(hs, true);
    CHECK(hs.hue == 0 && hs.saturation == 25 && (*hs.hueHidden)[0] == -40);
    const auto hsBytes = encodeAdjustment(hs);
    const auto hsBack = decodeAdjustment(hsBytes.data(), hsBytes.size());
    CHECK(hsBack && hsBack->hueHidden == hs.hueHidden);
    // Une pipette repasse en points
    curvesEyedropper(inv, PointPicker::White, {0.9f, 0.9f, 0.9f});
    CHECK(!inv.curvePencil);
}

static void testGradientBake()
{
    // Cuisson des dégradés (règles de PhotoCraft)
    using img::GradientMethod;
    const std::vector<std::pair<float, std::array<float, 3>>> bw{{0, {0, 0, 0}}, {1, {1, 1, 1}}};
    const auto at = [](const std::vector<std::pair<float, std::array<float, 3>>>& st, float t) {
        for (size_t k = 0; k + 1 < st.size(); ++k)
            if (t >= st[k].first && t <= st[k + 1].first) {
                const float u = (t - st[k].first) / std::max(st[k + 1].first - st[k].first, 1e-6f);
                return st[k].second[0] + (st[k + 1].second[0] - st[k].second[0]) * u;
            }
        return st.back().second[0];
    };
    CHECK(img::bakeGradientColors(bw, {}, 0, GradientMethod::Classic).size() == 2); // tel quel
    CHECK(std::abs(at(img::bakeGradientColors(bw, {0.25f}, 0, GradientMethod::Classic), 0.25f) - 0.5f) < 0.01f); // milieu à 25 %
    CHECK(std::abs(at(img::bakeGradientColors(bw, {}, 1, GradientMethod::Classic), 0.25f) - 0.203f) < 0.01f); // lissage 100 %
    CHECK(std::abs(at(img::bakeGradientColors(bw, {}, 1, GradientMethod::Classic), 0.5f) - 0.5f) < 0.01f);
    CHECK(std::abs(at(img::bakeGradientColors(bw, {}, 0, GradientMethod::Perceptual), 0.5f) - 0.389f) < 0.01f); // Oklab
    CHECK(std::abs(at(img::bakeGradientColors(bw, {}, 0, GradientMethod::Linear), 0.5f) - 0.735f) < 0.01f);    // lumière linéaire
    CHECK(std::abs(at(img::bakeGradientColors(bw, {}, 0, GradientMethod::Smooth), 0.5f) - 0.389f) < 0.01f);    // Lisse : 0,4974 en Oklab
    // Opacité : 60 % uniforme en Linéaire sort à 47 % (mesure de Photoshop citée par PhotoCraft)
    const auto o = img::bakeGradientOpacity({{0, 0.6f}, {1, 0.6f}}, {}, 0, GradientMethod::Linear);
    CHECK(std::abs(o[48].second - 0.47f) < 0.015f);
    // Courbe de transfert : méthode, lissage et milieux suivent l'enregistrement ; un ancien codage les ignore
    img::Adjustment a{.kind = img::Adjustment::Kind::GradientMap};
    a.gradientMethod = GradientMethod::Perceptual;
    a.gradientSmoothness = 0.5f;
    a.gradientMidpoints = {0.3f};
    const auto bytes = img::encodeAdjustment(a);
    const auto back = img::decodeAdjustment(bytes.data(), bytes.size());
    CHECK(back && back->gradientMethod == GradientMethod::Perceptual && back->gradientSmoothness == 0.5f && back->gradientMidpoints == std::vector<float>{0.3f});
    const auto old = img::decodeAdjustment(bytes.data(), bytes.size() - 16);
    CHECK(old && old->gradientMethod == GradientMethod::Classic && old->gradientMidpoints.empty());
    // Le réglage suit la méthode : le gris du milieu est plus sombre en Perceptive
    img::Adjustment classic{.kind = img::Adjustment::Kind::GradientMap};
    img::Adjustment perceptual = classic;
    perceptual.gradientMethod = GradientMethod::Perceptual;
    CHECK(img::adjustColor(perceptual, {128, 128, 128, 255}).r + 20 < img::adjustColor(classic, {128, 128, 128, 255}).r);
}

static void testTurnAdjustmentMask()
{
    // Calque de réglage : la rotation tourne son masque autour du centre de son contenu (PhotoCraft)
    img::Layer l;
    l.adjustment = std::make_shared<const img::Adjustment>(img::Adjustment{.kind = img::Adjustment::Kind::Invert});
    img::LayerMask m(255);
    m.pixels.fillRect({0, 0, 4, 2}, {0, 0, 0, 255});
    l.mask = m;
    img::turnLayer(l, img::Turn::Rotate90Cw);
    uint8_t row[6];
    img::readMaskRow(*l.mask, 0, 0, 6, row);
    CHECK(row[0] == 255 && row[1] == 0 && row[2] == 0 && row[3] == 255);
    img::readMaskRow(*l.mask, 0, 2, 6, row);
    CHECK(row[1] == 0 && row[2] == 0);
    img::readMaskRow(*l.mask, 0, 3, 6, row);
    CHECK(row[1] == 255);
}

static void testAdvancedBlending()
{
    std::vector<uint8_t> out(10 * 4 * 4);
    const auto px = [&out](int x) { return img::Rgba8{out[x * 4], out[x * 4 + 1], out[x * 4 + 2], out[x * 4 + 3]}; };
    {
        // Couche V décochée : le rouge sur du blanc garde le vert de dessous (jaune)
        img::Document d(10, 4);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 10, 4}, {255, 255, 255, 255});
        const int red = d.addLayer("Rouge");
        d.layer(red).pixels.fillRect({0, 0, 10, 4}, {255, 0, 0, 255});
        d.layer(red).advanced.excluded = 2;
        d.composite(d.bounds(), out.data(), 40);
        CHECK((px(3) == img::Rgba8{255, 255, 0, 255}));
    }
    {
        // Fusion si, calque sous-jacent : point noir à 128 ; à gauche (100) le calque noir est caché
        img::Document d(10, 4);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 5, 4}, {100, 100, 100, 255});
        d.layer(0).pixels.fillRect({5, 0, 5, 4}, {200, 200, 200, 255});
        const int black = d.addLayer("Noir");
        d.layer(black).pixels.fillRect({0, 0, 10, 4}, {0, 0, 0, 255});
        d.layer(black).advanced.blendIf[0][1].black[0] = d.layer(black).advanced.blendIf[0][1].black[1] = 128;
        d.composite(d.bounds(), out.data(), 40);
        CHECK((px(2) == img::Rgba8{100, 100, 100, 255}) && (px(7) == img::Rgba8{0, 0, 0, 255}));
        // Fichier natif
        const auto bytes = img::encodeDocument(d);
        img::Document back(1, 1);
        std::string error;
        CHECK(img::decodeDocument(bytes.data(), bytes.size(), back, error) && back.layer(black).advanced == d.layer(black).advanced);
        CHECK(back.layer(0).advanced.isDefault());
    }
    {
        // Ce calque : point blanc séparé 140/160, gris 152 sur du noir : 9/21 du calque (Photoshop)
        img::Document d(10, 4);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 10, 4}, {0, 0, 0, 255});
        const int g = d.addLayer("Gris");
        d.layer(g).pixels.fillRect({0, 0, 10, 4}, {152, 152, 152, 255});
        d.layer(g).advanced.blendIf[0][0].white[0] = 140;
        d.layer(g).advanced.blendIf[0][0].white[1] = 160;
        d.composite(d.bounds(), out.data(), 40);
        CHECK(std::abs(px(4).r - 65) <= 1);
    }
    {
        // Base blanche à 50 % sur du noir, calque bleu écrêté en Produit : en groupe (0, 0, 128) ; un par un, le
        // bleu multiplie le gris déjà posé, dans la forme de la base à 50 % : (64, 64, 128)
        img::Document d(10, 4);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 10, 4}, {0, 0, 0, 255});
        const int base = d.addLayer("Base");
        d.layer(base).pixels.fillRect({0, 0, 10, 4}, {255, 255, 255, 255});
        d.layer(base).opacity = 128;
        const int blue = d.addLayer("Bleu");
        d.layer(blue).pixels.fillRect({0, 0, 10, 4}, {0, 0, 255, 255});
        d.layer(blue).blend = img::BlendMode::Multiply;
        CHECK(d.setClipped(blue, true));
        d.composite(d.bounds(), out.data(), 40);
        CHECK(px(3).r <= 1 && std::abs(px(3).b - 128) <= 1);
        d.layer(base).advanced.blendClipped = false;
        d.composite(d.bounds(), out.data(), 40);
        CHECK(std::abs(px(3).r - 64) <= 1 && std::abs(px(3).g - 64) <= 1 && std::abs(px(3).b - 128) <= 1);
    }
    {
        // Masquage (règle de PhotoCraft) : fond blanc, calque bleu, puis un groupe en passe-transmission avec un
        // calque vert et, au-dessus, un carré rouge à 0 % de fond qui perce
        img::Document d(10, 4);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 10, 4}, {255, 255, 255, 255});
        d.layer(0).background = true;
        const int blue = d.addLayer("Bleu");
        d.layer(blue).pixels.fillRect({0, 0, 10, 4}, {0, 0, 255, 255});
        const int green = d.addLayer("Vert");
        d.layer(green).pixels.fillRect({0, 0, 10, 4}, {0, 255, 0, 255});
        const int red = d.addLayer("Trou");
        d.layer(red).pixels.fillRect({2, 0, 4, 4}, {255, 0, 0, 255});
        d.layer(red).fillOpacity = 0;
        const int g = d.groupLayers(green, red, "Groupe");
        CHECK(g >= 0 && d.layer(g).blend == img::BlendMode::PassThrough);
        const int hole = g - 1; // le carré est le calque du haut du groupe
        CHECK(d.layer(hole).name == "Trou");
        d.composite(d.bounds(), out.data(), 40);
        CHECK((px(3) == img::Rgba8{0, 255, 0, 255}));
        // Faible : jusqu'au bas du groupe (le bleu dessous) ; fort : jusqu'à l'arrière-plan (blanc)
        d.layer(hole).advanced.knockout = 1;
        d.composite(d.bounds(), out.data(), 40);
        CHECK((px(3) == img::Rgba8{0, 0, 255, 255}) && (px(8) == img::Rgba8{0, 255, 0, 255}));
        d.layer(hole).advanced.knockout = 2;
        d.composite(d.bounds(), out.data(), 40);
        CHECK((px(3) == img::Rgba8{255, 255, 255, 255}));
        // Opacité du calque à 50 % : la moitié du masquage
        d.layer(hole).opacity = 128;
        d.composite(d.bounds(), out.data(), 40);
        CHECK(std::abs(px(3).r - 128) <= 1 && std::abs(px(3).g - 255) <= 1 && std::abs(px(3).b - 128) <= 1);
        // Groupe isolé (Normal) : le masquage fort s'arrête à son bas transparent, et le bleu se voit
        d.layer(hole).opacity = 255;
        d.layer(g).blend = img::BlendMode::Normal;
        d.composite(d.bounds(), out.data(), 40);
        CHECK((px(3) == img::Rgba8{0, 0, 255, 255}));
    }
    {
        // Options de groupe des effets (règles de PhotoCraft) sur un document 20 × 20 blanc
        using img::Effect;
        using img::FxKind;
        img::Document d(20, 20);
        d.addLayer("Fond");
        d.layer(0).pixels.fillRect({0, 0, 20, 20}, {255, 255, 255, 255});
        const int sq = d.addLayer("Carré");
        d.layer(sq).pixels.fillRect({6, 6, 8, 8}, {255, 0, 0, 255});
        std::vector<uint8_t> big(20 * 20 * 4);
        const auto at = [&](int x, int y) {
            d.composite(d.bounds(), big.data(), 80);
            const uint8_t* p = big.data() + (y * 20 + x) * 4;
            return img::Rgba8{p[0], p[1], p[2], p[3]};
        };
        img::LayerStyle st;
        Effect overlay = img::defaultEffect(FxKind::ColorOverlay);
        overlay.color = {0, 0, 1};
        st.items = {overlay};
        d.layer(sq).style = std::make_shared<const img::LayerStyle>(st);
        // Fond à 0 % : l'incrustation se voit quand même ; fusionnée avec les effets intérieurs, elle disparaît
        d.layer(sq).fillOpacity = 0;
        CHECK((at(10, 10) == img::Rgba8{0, 0, 255, 255}));
        d.layer(sq).advanced.blendInterior = true;
        CHECK((at(10, 10) == img::Rgba8{255, 255, 255, 255}));
        d.layer(sq).advanced.blendInterior = false;
        d.layer(sq).fillOpacity = 255;
        // Sans « Les calques transparents définissent la forme », l'incrustation couvre tout le calque
        CHECK((at(2, 2) == img::Rgba8{255, 255, 255, 255}));
        d.layer(sq).advanced.transparencyShapes = false;
        CHECK((at(2, 2) == img::Rgba8{0, 0, 255, 255}));
        d.layer(sq).advanced.transparencyShapes = true;
        // Contour extérieur, moitié droite masquée : par défaut le contour suit le bord du masque (x = 10) ;
        // « Le masque de fusion masque les effets » : contour du carré entier, puis caché à droite
        Effect stroke = img::defaultEffect(FxKind::Stroke);
        stroke.color = {0, 0, 0};
        stroke.size = 1;
        st.items = {stroke};
        d.layer(sq).style = std::make_shared<const img::LayerStyle>(st);
        img::LayerMask m(255);
        m.pixels.fillRect({10, 0, 10, 20}, {0, 0, 0, 255});
        d.layer(sq).mask = m;
        CHECK((at(10, 10) == img::Rgba8{0, 0, 0, 255}));
        d.layer(sq).advanced.maskHidesEffects = true;
        CHECK((at(10, 10) == img::Rgba8{255, 255, 255, 255}) && (at(5, 10) == img::Rgba8{0, 0, 0, 255}));
    }
}

// Opacité de fond : comme l'opacité en mode Normal ; pour les huit modes spéciaux, elle change le mélange
// (PhotoCraft) : Différence à 0 % de fond ne change plus rien, Densité linéaire - à 50 % ajoute la moitié
static void testFillOpacity()
{
    const auto one = [](img::Rgba8 back, img::Rgba8 top, img::BlendMode mode, uint8_t opacity, uint8_t fill) {
        uint8_t d[4] = {back.r, back.g, back.b, back.a}, s[4] = {top.r, top.g, top.b, top.a};
        img::blendRowFill(d, s, 1, opacity, fill, mode);
        return img::Rgba8{d[0], d[1], d[2], d[3]};
    };
    const img::Rgba8 grey{100, 100, 100, 255}, white{255, 255, 255, 255};
    CHECK((one(grey, white, img::BlendMode::Normal, 255, 128) == one(grey, white, img::BlendMode::Normal, 128, 255)));
    CHECK((one(grey, white, img::BlendMode::Difference, 255, 0) == grey));
    CHECK((one(grey, white, img::BlendMode::Difference, 0, 255) == grey));
    CHECK((one(grey, white, img::BlendMode::Difference, 255, 255) == img::Rgba8{155, 155, 155, 255}));
    const img::Rgba8 add = one(grey, white, img::BlendMode::Add, 255, 128);
    CHECK(std::abs(add.r - 228) <= 1);
    // Sur du transparent, le fond reste une couverture
    const img::Rgba8 alone = one({0, 0, 0, 0}, white, img::BlendMode::Difference, 255, 128);
    CHECK(std::abs(alone.a - 128) <= 1);
    // Fichier natif
    img::Document d(2, 2);
    d.addLayer("Calque");
    d.layer(0).fillOpacity = 77;
    d.layer(0).color = 6; // couleur du calque (Bleu)
    const auto bytes = img::encodeDocument(d);
    img::Document back(1, 1);
    std::string error;
    CHECK(img::decodeDocument(bytes.data(), bytes.size(), back, error) && back.layer(0).fillOpacity == 77 && back.layer(0).color == 6);
}

// Filtres : noyau du flou gaussien (variance exacte sous 1), boîtes de Kovesi, flou d'un point, bords prolongés
// (un aplat ne change pas), accentuation et seuil, bruit stable, médiane qui enlève un point isolé, moyenne
static void testFilters()
{
    using img::FloatImage;
    const auto variance = [](const std::vector<float>& k) {
        float v = 0;
        const float r = static_cast<float>(k.size() / 2);
        for (size_t i = 0; i < k.size(); ++i) v += k[i] * (i - r) * (i - r);
        return v;
    };
    CHECK(std::abs(variance(img::gaussianBlurKernel(0.5f)) - 0.25f) < 1e-3f);
    CHECK(std::abs(variance(img::gaussianBlurKernel(2)) - 4) < 0.05f);
    const std::vector<int> boxes = img::boxesForGauss(10, 3);
    float var = 0;
    for (int wdt : boxes) {
        CHECK(wdt % 2 == 1);
        var += (wdt * wdt - 1) / 12.0f;
    }
    CHECK(std::abs(var - 100) < 4); // approximation de Kovesi : 19, 19, 21
    const auto flat = [](int w, int h, float r, float g, float b) {
        FloatImage px(static_cast<size_t>(w) * h * 4);
        for (size_t i = 0; i < px.size(); i += 4) {
            px[i] = r;
            px[i + 1] = g;
            px[i + 2] = b;
            px[i + 3] = 1;
        }
        return px;
    };
    // Aplat : aucun filtre de voisinage ne le change (bords prolongés)
    for (float radius : {0.6f, 3.0f, 12.0f}) {
        FloatImage px = flat(20, 10, 0.2f, 0.4f, 0.6f);
        img::gaussianBlur(px, 20, 10, radius);
        CHECK(std::abs(px[0] - 0.2f) < 1e-4f && std::abs(px[(5 * 20 + 19) * 4 + 2] - 0.6f) < 1e-4f && std::abs(px[3] - 1) < 1e-4f);
    }
    // Un point blanc sur du noir : la somme se conserve, le centre est le maximum
    FloatImage dot = flat(21, 21, 0, 0, 0);
    dot[(10 * 21 + 10) * 4] = 1;
    img::gaussianBlur(dot, 21, 21, 2);
    float sum = 0;
    for (size_t i = 0; i < dot.size(); i += 4) sum += dot[i];
    CHECK(std::abs(sum - 1) < 1e-3f && dot[(10 * 21 + 10) * 4] > dot[(10 * 21 + 11) * 4] && dot[(10 * 21 + 11) * 4] > dot[(10 * 21 + 12) * 4]);
    // Plus flou : le noyau de Photoshop (centre 2/14)
    FloatImage more = flat(5, 5, 0, 0, 0);
    more[(2 * 5 + 2) * 4] = 1;
    img::blurMore(more, 5, 5);
    CHECK(std::abs(more[(2 * 5 + 2) * 4] - 2.0f / 14) < 1e-5f && std::abs(more[(1 * 5 + 1) * 4] - 1.0f / 14) < 1e-5f);
    // Accentuation : un bord s'accentue ; sous le seuil, rien ne change
    FloatImage edge = flat(10, 1, 0.4f, 0.4f, 0.4f);
    for (int x = 5; x < 10; ++x) edge[x * 4] = 0.6f;
    FloatImage sharp = edge;
    img::unsharpMask(sharp, 10, 1, 100, 1, 0);
    CHECK(sharp[5 * 4] > 0.6f && sharp[4 * 4] < 0.4f);
    FloatImage kept = edge;
    img::unsharpMask(kept, 10, 1, 100, 1, 200);
    CHECK(kept == edge);
    // Bruit : même résultat à la même position, couches égales en monochromatique
    FloatImage n1 = flat(8, 8, 0.5f, 0.5f, 0.5f), n2 = n1;
    img::addNoise(n1, 8, 8, 3, 4, 50, false, true, 7);
    img::addNoise(n2, 8, 8, 3, 4, 50, false, true, 7);
    CHECK(n1 == n2 && n1[0] == n1[1] && n1[1] == n1[2] && n1[0] != 0.5f);
    // Médiane : un point isolé disparaît
    FloatImage spot = flat(9, 9, 0, 0, 0);
    spot[(4 * 9 + 4) * 4] = 1;
    img::median(spot, 9, 9, 1);
    CHECK(spot[(4 * 9 + 4) * 4] == 0);
    // Antipoussière : sous le seuil, le point reste
    FloatImage dust = flat(9, 9, 0, 0, 0);
    dust[(4 * 9 + 4) * 4] = 20 / 255.0f;
    img::median(dust, 9, 9, 1, 30);
    CHECK(dust[(4 * 9 + 4) * 4] > 0);
    // Flou de surface : un bord franc reste net, un faible écart est lissé
    FloatImage surf = flat(10, 1, 0, 0, 0);
    for (int x = 5; x < 10; ++x) surf[x * 4] = 1;
    surf[1 * 4] = 4 / 255.0f;
    img::surfaceBlur(surf, 10, 1, 2, 15);
    CHECK(surf[4 * 4] == 0 && surf[5 * 4] == 1 && surf[1 * 4] < 4 / 255.0f && surf[0] > 0);
    // Passe-haut : un aplat devient gris moyen
    FloatImage hp = flat(6, 6, 0.8f, 0.2f, 0.5f);
    img::highPass(hp, 6, 6, 2);
    CHECK(std::abs(hp[0] - 0.5f) < 1e-4f && std::abs(hp[1] - 0.5f) < 1e-4f);
    // Grand rayon : le résultat vaut 0,5 + (original − flou gaussien), moyennes comprises (PhotoCraft)
    FloatImage wide = flat(90, 3, 0, 0, 0);
    for (int y = 0; y < 3; ++y)
        for (int x = 45; x < 90; ++x) wide[static_cast<size_t>(y * 90 + x) * 4] = 1;
    FloatImage soft = wide;
    const FloatImage hard = wide;
    img::gaussianBlur(soft, 90, 3, 80);
    img::highPass(wide, 90, 3, 80);
    for (size_t i = 0; i < wide.size(); i += 4) CHECK(std::abs(wide[i] - std::clamp(0.5f + hard[i] - soft[i], 0.0f, 1.0f)) < 1e-4f);
    // Maximum : un point blanc devient un carré de 3 × 3 (Équerrage)
    FloatImage mx = flat(7, 7, 0, 0, 0);
    mx[(3 * 7 + 3) * 4] = 1;
    img::minMax(mx, 7, 7, 1, true, false);
    CHECK(mx[(2 * 7 + 2) * 4] == 1 && mx[(4 * 7 + 4) * 4] == 1 && mx[(1 * 7 + 3) * 4] == 0);
    // Arrondi : disque de rayon r + 0,5, demi-largeurs mesurées sur Photoshop par ligne dy = 0, 1… (PhotoCraft #15156)
    const std::pair<float, std::vector<int>> discs[] = {{1.0f, {1, 1}}, {2.0f, {2, 2, 1}}, {3.0f, {3, 3, 2, 1}}, {5.0f, {5, 5, 5, 4, 3, 2}}, {5.9f, {5, 5, 5, 4, 3, 2}}};
    for (const auto& [radius, rows] : discs) {
        FloatImage mr = flat(41, 31, 1, 1, 1);
        mr[(15 * 41 + 20) * 4] = 0;
        img::minMax(mr, 41, 31, radius, false, true);
        for (int dy = -static_cast<int>(rows.size()); dy <= static_cast<int>(rows.size()); ++dy) {
            int half = -1;
            while (half < 19 && mr[(static_cast<size_t>(15 + dy) * 41 + 20 + half + 1) * 4] < 0.5f) ++half;
            const size_t k = static_cast<size_t>(std::abs(dy));
            CHECK(half == (k < rows.size() ? rows[k] : -1));
        }
    }
    // Minimum : le point disparaît
    FloatImage mn = flat(7, 7, 0, 0, 0);
    mn[(3 * 7 + 3) * 4] = 1;
    img::minMax(mn, 7, 7, 1, false, false);
    CHECK(mn[(3 * 7 + 3) * 4] == 0);
    // Translation : remplissage, bouclage, répétition
    FloatImage off = flat(4, 1, 0, 0, 0);
    for (int x = 0; x < 4; ++x) off[x * 4] = x / 3.0f;
    const float none[4] = {0, 0, 0, 0};
    FloatImage o1 = off, o2 = off, o3 = off;
    img::offset(o1, 4, 1, 1, 0, img::Undefined::Fill, none);
    img::offset(o2, 4, 1, 1, 0, img::Undefined::Wrap, none);
    img::offset(o3, 4, 1, 1, 0, img::Undefined::Repeat, none);
    CHECK(o1[3] == 0 && o1[4] == off[0] && o2[0] == off[12] && o3[0] == off[0] && o3[4] == off[0]);
    // Mosaïque : cellules alignées sur le document
    FloatImage mos = flat(4, 1, 0, 0, 0);
    mos[0] = 1;
    img::mosaic(mos, 4, 1, 1, 0, 2); // l'image commence à x = 1 : cellules [0, 2) et [2, 4) du document
    CHECK(mos[0] == 1 && std::abs(mos[4] - 0) < 1e-6f && mos[12] == 0);
    // Estampage : un aplat devient gris moyen ; Tracé des contours : un aplat devient blanc ; Solarisation
    FloatImage emb = flat(5, 5, 0.3f, 0.6f, 0.9f);
    img::emboss(emb, 5, 5, 135, 3, 100);
    CHECK(std::abs(emb[0] - 0.5f) < 1e-5f && emb[1] == emb[0]);
    FloatImage fe = flat(5, 5, 0.3f, 0.6f, 0.9f);
    img::findEdges(fe, 5, 5);
    CHECK(std::abs(fe[0] - 1) < 1e-5f);
    FloatImage sol = flat(1, 1, 0.2f, 0.8f, 0.5f);
    img::solarize(sol, 1, 1);
    CHECK(std::abs(sol[0] - 0.2f) < 1e-6f && std::abs(sol[1] - 0.2f) < 1e-5f && sol[2] == 0.5f);
    // Flou directionnel horizontal : une ligne verticale s'étale à l'horizontale seulement
    FloatImage mot = flat(11, 5, 0, 0, 0);
    for (int y = 0; y < 5; ++y) mot[(y * 11 + 5) * 4] = 1;
    img::motionBlur(mot, 11, 5, 0, 4);
    CHECK(mot[(2 * 11 + 3) * 4] > 0 && mot[(2 * 11 + 5) * 4] < 1 && std::abs(mot[(0 * 11 + 4) * 4] - mot[(4 * 11 + 4) * 4]) < 1e-5f);
    // Flou radial (Zoom) : le centre ne bouge pas, un aplat reste un aplat
    FloatImage rad = flat(9, 9, 0.3f, 0.3f, 0.3f);
    img::radialBlur(rad, 9, 9, {0, 0, 9, 9}, 50, img::RadialMethod::Zoom, 1, 0.5f, 0.5f);
    CHECK(std::abs(rad[0] - 0.3f) < 1e-4f && std::abs(rad[(4 * 9 + 4) * 4] - 0.3f) < 1e-4f);
    // Torsions : hors de l'ellipse, rien ne change ; Tourbillon garde le centre
    FloatImage tw = flat(11, 11, 0, 0, 0);
    for (int x = 0; x < 11; ++x) tw[(5 * 11 + x) * 4] = 1; // ligne horizontale au centre
    FloatImage tw0 = tw;
    img::twirl(tw, 11, 11, {0, 0, 11, 11}, 90);
    CHECK(tw[0] == tw0[0] && tw[(5 * 11 + 5) * 4] > 0.5f && tw[(5 * 11 + 3) * 4] < 1);
    FloatImage sph = flat(11, 11, 0.4f, 0.4f, 0.4f);
    img::spherize(sph, 11, 11, {0, 0, 11, 11}, 100, img::SpherizeMode::Normal);
    img::pinch(sph, 11, 11, {0, 0, 11, 11}, 50);
    img::ripple(sph, 11, 11, {0, 0, 11, 11}, 100, img::RippleSize::Medium);
    img::wave(sph, 11, 11, {0, 0, 11, 11}, img::WaveSpec{});
    img::polarCoordinates(sph, 11, 11, {0, 0, 11, 11}, true);
    CHECK(std::abs(sph[(3 * 11 + 7) * 4] - 0.4f) < 1e-4f && std::abs(sph[3] - 1) < 1e-4f); // un aplat reste un aplat
    // Nuages : opaques, entre les deux couleurs, variés ; même graine, même résultat ; par différence sur du noir,
    // les mêmes nuages
    const float black[3] = {0, 0, 0}, white[3] = {1, 1, 1};
    FloatImage cl(64 * 64 * 4, 0.0f), cl2 = cl;
    img::clouds(cl, 64, 64, 3, false, black, white);
    img::clouds(cl2, 64, 64, 3, false, black, white);
    float lo = 1, hi = 0;
    for (size_t i = 0; i < cl.size(); i += 4) {
        lo = std::min(lo, cl[i]);
        hi = std::max(hi, cl[i]);
    }
    CHECK(cl == cl2 && cl[3] == 1 && hi - lo > 0.3f && cl[0] == cl[1]);
    FloatImage dc = flat(64, 64, 0, 0, 0);
    img::clouds(dc, 64, 64, 3, true, black, white);
    CHECK(std::abs(dc[100 * 4] - cl[100 * 4]) < 1e-6f);
    // Facettes, Fragmentation : un aplat reste un aplat
    FloatImage fa = flat(8, 8, 0.2f, 0.5f, 0.7f);
    img::facet(fa, 8, 8);
    img::fragment(fa, 8, 8);
    CHECK(std::abs(fa[(3 * 8 + 3) * 4 + 1] - 0.5f) < 1e-5f);
    // Diffusion : les pixels viennent du voisinage (un aplat reste un aplat) ; Courbes de niveau
    FloatImage df = flat(8, 8, 0.3f, 0.3f, 0.3f);
    img::diffuse(df, 8, 8, 0, 0, img::DiffuseMode::Normal, 5);
    CHECK(std::abs(df[0] - 0.3f) < 1e-6f);
    FloatImage tc = flat(6, 1, 0, 0, 0);
    for (int x = 3; x < 6; ++x) tc[x * 4] = 1;
    img::traceContour(tc, 6, 1, 128, false);
    CHECK(tc[2 * 4] == 0 && tc[0] == 1 && tc[3 * 4] == 1); // ligne du côté inférieur du bord
    // Soufflerie : un trait clair laisse une traînée sous le vent (vent venant de la gauche : vers la droite)
    FloatImage wd = flat(40, 4, 0, 0, 0);
    for (int y = 0; y < 4; ++y) wd[(y * 40 + 10) * 4] = 1;
    img::wind(wd, 40, 4, 0, 0, img::WindMethod::Blast, false, 1);
    float trail = 0;
    for (int y = 0; y < 4; ++y)
        for (int x = 11; x < 40; ++x) trail += wd[(y * 40 + x) * 4];
    CHECK(trail > 0);
    // Désentrelacement : la ligne 2 (paire) prend la moyenne des lignes 1 et 3
    FloatImage di = flat(1, 3, 0, 0, 0);
    di[0] = 1;
    di[4] = 0.3f;
    img::deinterlace(di, 1, 3, true, true);
    CHECK(std::abs(di[4] - 0.5f) < 1e-5f);
    // Couleurs NTSC : le gris ne change pas, un rouge vif est atténué
    FloatImage nt = flat(2, 1, 0.5f, 0.5f, 0.5f);
    nt[4] = 1;
    nt[5] = nt[6] = 0;
    img::ntscColors(nt, 2, 1);
    CHECK(nt[0] == 0.5f && nt[4] < 1 && nt[5] > 0);
    // Personnalisé : le noyau identité ne change rien ; décalage
    std::array<float, 25> idk{};
    idk[12] = 1;
    FloatImage cu = flat(4, 4, 0.2f, 0.4f, 0.6f);
    img::customKernel(cu, 4, 4, idk, 1, 51);
    CHECK(std::abs(cu[0] - 0.4f) < 1e-5f);
    // TSL/TSI : RVB vers TSI puis retour
    FloatImage hs = flat(1, 1, 0.8f, 0.4f, 0.2f), hs0 = hs;
    img::hsbHsl(hs, 1, 1, img::HsbModel::Rgb, img::HsbModel::Hsb);
    CHECK(std::abs(hs[2] - 0.8f) < 1e-5f);
    img::hsbHsl(hs, 1, 1, img::HsbModel::Hsb, img::HsbModel::Rgb);
    CHECK(std::abs(hs[0] - hs0[0]) < 1e-5f && std::abs(hs[1] - hs0[1]) < 1e-5f && std::abs(hs[2] - hs0[2]) < 1e-5f);
    // Cristallisation, Mezzo-tinto, Demi-teintes : un aplat reste un aplat (ou des valeurs pures)
    FloatImage cr = flat(30, 30, 0.2f, 0.4f, 0.6f);
    img::crystallize(cr, 30, 30, 0, 0, 10, 1);
    CHECK(std::abs(cr[(15 * 30 + 15) * 4 + 1] - 0.4f) < 1e-5f);
    FloatImage mz = flat(10, 10, 0.5f, 0.5f, 0.5f);
    img::mezzotint(mz, 10, 10, 0, 0, img::MezzotintType::FineDots, 2);
    CHECK(mz[0] == 0 || mz[0] == 1);
    FloatImage ht = flat(20, 20, 1, 1, 1);
    const float angles[3] = {108, 162, 90};
    img::colorHalftone(ht, 20, 20, 8, angles);
    CHECK(ht[(10 * 20 + 10) * 4] == 1); // blanc : aucun point
    FloatImage po = flat(20, 20, 0, 0, 0);
    const float bgw[3] = {1, 1, 1};
    img::pointillize(po, 20, 20, 0, 0, 5, 3, bgw);
    bool someWhite = false, someBlack = false;
    for (size_t i = 0; i < po.size(); i += 4) {
        someWhite = someWhite || po[i] > 0.9f; // fond
        someBlack = someBlack || po[i] < 0.1f; // points
    }
    CHECK(someWhite && someBlack);
    // Cisaillement : un décalage constant d'une demi-largeur déplace chaque ligne de w / 4 ; Zigzag garde un aplat
    FloatImage sh = flat(8, 2, 0, 0, 0);
    sh[0] = 1;
    img::shear(sh, 8, 2, {0, 0, 8, 2}, {{0, 0.5f}, {1, 0.5f}}, true);
    CHECK(sh[2 * 4] > 0.9f && sh[0] < 0.1f);
    FloatImage zz = flat(9, 9, 0.6f, 0.6f, 0.6f);
    img::zigzag(zz, 9, 9, {0, 0, 9, 9}, 50, 5, img::ZigZagStyle::PondRipples);
    CHECK(std::abs(zz[(4 * 9 + 2) * 4] - 0.6f) < 1e-4f);
    // Flou optimisé : le bruit faible est lissé, un bord franc reste ; Contour seul : blanc sur le bord, noir ailleurs
    FloatImage sb = flat(10, 1, 0.2f, 0.2f, 0.2f);
    for (int x = 5; x < 10; ++x) sb[x * 4] = 0.9f;
    sb[1 * 4] = 0.25f;
    FloatImage sbEdge = sb;
    img::smartBlur(sb, 10, 1, 2, 25, 2, img::SmartBlurMode::Normal);
    CHECK(sb[1 * 4] < 0.25f && sb[4 * 4] < 0.3f && sb[5 * 4] > 0.85f);
    img::smartBlur(sbEdge, 10, 1, 2, 25, 2, img::SmartBlurMode::EdgeOnly);
    CHECK(sbEdge[4 * 4] == 1 && sbEdge[2 * 4] == 0);
    // Fibres : entre les deux couleurs ; Netteté optimisée accentue un bord
    FloatImage fi(16 * 16 * 4, 0.0f);
    img::fibers(fi, 16, 16, 16, 4, 1, black, white);
    CHECK(fi[3] == 1 && fi[0] >= 0 && fi[0] <= 1);
    FloatImage ss = edge;
    img::smartSharpen(ss, 10, 1, 100, 1, 10);
    CHECK(ss[5 * 4] > 0.6f && ss[4 * 4] < 0.4f);
    // Carrelage sans décalage : l'image ne change pas ; avec décalage, des vides prennent l'arrière-plan
    FloatImage ti = flat(20, 20, 0.2f, 0.2f, 0.2f), ti0 = ti;
    const float red[3] = {1, 0, 0};
    img::tiles(ti, 20, 20, 4, 0, img::TileFill::Background, black, red, 1);
    CHECK(ti == ti0);
    img::tiles(ti, 20, 20, 4, 30, img::TileFill::Background, black, red, 1);
    bool gap = false;
    for (size_t i = 0; i < ti.size(); i += 4) gap = gap || ti[i] == 1;
    CHECK(gap);
    // Moyenne
    FloatImage two = flat(2, 1, 0, 0, 0);
    two[0] = 1;
    img::averageColor(two, 2, 1, nullptr);
    CHECK(std::abs(two[0] - 0.5f) < 1e-6f && std::abs(two[4] - 0.5f) < 1e-6f);
    // Rouge opaque et bleu à 50 % : moitié-moitié, l'alpha gardé ; un pixel transparent ne compte pas (PhotoCraft aeabc8d274)
    FloatImage three{1, 0, 0, 1, 0, 0, 1, 0.5f, 0, 0, 0, 0};
    img::averageColor(three, 3, 1, nullptr);
    CHECK(std::abs(three[0] - 0.5f) < 1e-6f && std::abs(three[6] - 0.5f) < 1e-6f && three[3] == 1 && three[7] == 0.5f);
    // Sur un calque, dosé par la sélection : seule la moitié gauche change
    img::Layer l;
    l.pixels.fillRect({0, 0, 10, 10}, {0, 0, 0, 255});
    l.pixels.fillRect({0, 0, 10, 5}, {255, 255, 255, 255});
    const img::Mask sel = img::Mask::rect(10, 10, {0, 0, 5, 10});
    img::applyFilter(l, {0, 0, 10, 10}, sel, false, [](FloatImage& px, int w, int h, int, int) { img::gaussianBlur(px, w, h, 2); });
    CHECK(l.pixels.pixel(2, 4).r < 250 && l.pixels.pixel(7, 4).r == 255);
}

static void testRetouch()
{
    using img::ToneRange;
    // Densité − sur les tons moyens : le gris moyen bouge le plus, le noir reste noir
    const auto dodge = [](float v) {
        float c[3] = {v, v, v};
        img::dodgeBurn(c, 0.5f, ToneRange::Midtones, false, true);
        return c[0] - v;
    };
    CHECK(dodge(0.5f) > 0.1f);
    CHECK(dodge(0.5f) > 2 * dodge(0.1f) && dodge(0.5f) > 2 * dodge(0.95f));
    CHECK(dodge(0) == 0);
    {
        float c[3] = {0.5f, 0.5f, 0.5f};
        img::dodgeBurn(c, 0.5f, ToneRange::Midtones, true, true);
        CHECK(c[0] < 0.45f);
        // Protéger les tons garde la teinte
        float h[3] = {0.6f, 0.3f, 0.2f};
        img::dodgeBurn(h, 0.8f, ToneRange::Midtones, false, true);
        CHECK(std::abs(h[0] / h[1] - 2.0f) < 0.05f);
    }
    // Gomme magique : distance « Spread » entre couleurs opaques (écarts opposés additionnés)
    {
        const uint8_t px[2 * 4] = {100, 100, 100, 255, 110, 90, 100, 255};
        CHECK(img::wandRegion(px, 2, 1, 8, 0, 0, 15, false, false).at(1, 0) == 255);
        CHECK(img::wandRegion(px, 2, 1, 8, 0, 0, 15, false, false, nullptr, nullptr, img::WandDistance::Spread).at(1, 0) == 0);
        CHECK(img::wandRegion(px, 2, 1, 8, 0, 0, 20, false, false, nullptr, nullptr, img::WandDistance::Spread).at(1, 0) == 255);
        // Demi-écarts (PhotoCraft #18064) : (101, 100, 100) a (B − R) / 2 = −1 (division vers le bas), donc 2 à Tolérance 1
        const uint8_t near[2 * 4] = {100, 100, 100, 255, 101, 100, 100, 255};
        CHECK(img::wandRegion(near, 2, 1, 8, 0, 0, 1, false, false, nullptr, nullptr, img::WandDistance::Spread).at(1, 0) == 255);
        CHECK(img::wandRegion(near, 2, 1, 8, 0, 0, 1, false, false, nullptr, nullptr, img::WandDistance::HalvedPairs).at(1, 0) == 0);
        CHECK(img::wandRegion(near, 2, 1, 8, 0, 0, 2, false, false, nullptr, nullptr, img::WandDistance::HalvedPairs).at(1, 0) == 255);
        // Lissage du RVB 8 bits (#11996) : un écart d'une composante s'efface sur 114 niveaux à Tolérance 32, des écarts de
        // même sens sur 255 ; le pixel voisin en diagonale compte, le pixel plus loin non
        const uint8_t row[4 * 2 * 4] = {100, 100, 100, 255, 150, 100, 100, 255, 0, 0, 0, 255, 0, 0, 0, 255,
                                        150, 150, 150, 255, 150, 150, 150, 255, 150, 150, 150, 255, 0, 0, 0, 255};
        img::Mask region = img::Mask::rect(4, 2, {0, 0, 1, 1});
        img::magicEraserFringe(row, 4, 2, 16, 0, 0, 32, region);
        CHECK(region.at(0, 0) == 255 && std::abs(region.at(1, 0) - 215) <= 1 && std::abs(region.at(0, 1) - 237) <= 1 && std::abs(region.at(1, 1) - 237) <= 1);
        CHECK(region.at(2, 1) == 0 && region.at(2, 0) == 0);
        img::Layer l;
        l.pixels.fillRect({0, 0, 4, 1}, {200, 100, 50, 255});
        const img::Rgba8 green{0, 255, 0, 255};
        CHECK(!img::magicErase(l, {0, 0, 4, 1}, img::Mask::rect(4, 1, {0, 0, 2, 1}), 1, {}, nullptr).empty());
        CHECK(l.pixels.pixel(0, 0).a == 0 && l.pixels.pixel(3, 0).a == 255);
        img::magicErase(l, {0, 0, 4, 1}, img::Mask::rect(4, 1, {2, 0, 2, 1}), 1, {}, &green);
        CHECK(l.pixels.pixel(3, 0) == green);
    }
    // Sur un masque : réponses mesurées de Photoshop sur un gris
    CHECK(std::abs(img::singleChannelMidtones(0.5f, false) - (0.5f + 0.094f * std::pow(0.5f, 0.2f) * 0.5f)) < 1e-6f);
    CHECK(img::singleChannelMidtones(0, true) == 0 && img::singleChannelMidtones(1, false) == 1);
    CHECK(std::abs(img::spongeSingleChannel(200 / 255.0f, 0.5f, false) - (128 + 72 * 0.9f) / 255.0f) < 1e-5f);
    CHECK(std::lround(img::spongeSingleChannel(32 / 255.0f, 0.5f, true) * 255) == 26);
    CHECK(img::toneCurve(0.1f, 0.5f, ToneRange::Shadows, false) - 0.1f > img::toneCurve(0.9f, 0.5f, ToneRange::Shadows, false) - 0.9f);
    // Eponge : réponse mesurée de Photoshop (un tampon de 40 px, espacement 25 %), à 2 niveaux près
    const uint8_t in[9][3] = {{200, 40, 40}, {40, 160, 60}, {40, 60, 200}, {220, 170, 140}, {230, 200, 40}, {90, 50, 30}, {180, 200, 230}, {128, 64, 192}, {255, 0, 0}};
    const auto check = [&](bool saturate, bool vibrance, float flow, const uint8_t (&want)[9][3]) {
        for (int i = 0; i < 9; ++i) {
            float c[3] = {in[i][0] / 255.0f, in[i][1] / 255.0f, in[i][2] / 255.0f};
            img::spongeRgb(c, flow, 0.25f, saturate, vibrance);
            for (int k = 0; k < 3; ++k) CHECK(std::abs(static_cast<int>(std::lround(c[k] * 255)) - want[i][k]) <= 2);
        }
    };
    const uint8_t sat[9][3] = {{211, 40, 40}, {40, 172, 62}, {40, 61, 211}, {227, 169, 135}, {235, 204, 38}, {97, 52, 30}, {176, 199, 235}, {133, 62, 204}, {255, 0, 0}};
    check(true, true, 0.5f, sat);
    const uint8_t desat[9][3] = {{193, 40, 40}, {41, 155, 60}, {40, 59, 193}, {213, 170, 144}, {226, 197, 42}, {87, 49, 31}, {184, 200, 225}, {126, 66, 185}, {248, 0, 0}};
    check(false, true, 0.5f, desat);
    const uint8_t plain[9][3] = {{189, 44, 44}, {47, 155, 65}, {43, 61, 188}, {216, 171, 144}, {226, 199, 54}, {87, 51, 33}, {182, 200, 227}, {125, 67, 183}, {237, 7, 7}};
    check(false, false, 0.5f, plain);

    // Traits sur un calque : moitié noire, moitié blanche
    const auto make = [] {
        img::Layer l;
        l.pixels.fillRect({0, 0, 40, 20}, {0, 0, 0, 255});
        l.pixels.fillRect({20, 0, 20, 20}, {255, 255, 255, 255});
        return l;
    };
    img::BrushSettings b;
    b.size = 10;
    b.hardness = 1;
    b.spacing = 0.25f;
    b.pressureSize = false;
    const img::Rect clip{0, 0, 40, 20};
    {
        // Goutte d'eau : le bord s'adoucit
        img::Layer l = make();
        img::RetouchSettings rs{.kind = img::RetouchKind::Blur};
        img::RetouchStroke st(l, b, rs, clip);
        st.begin(20, 5, 1);
        st.lineTo(20, 15, 1);
        CHECK(l.pixels.pixel(19, 10).r > 0 && l.pixels.pixel(20, 10).r < 255);
        CHECK(l.pixels.pixel(5, 10).r == 0); // hors de la forme
    }
    {
        // Netteté sans protection : gris 128 à côté d'un gris 64, le clair s'éclaircit
        img::Layer l;
        l.pixels.fillRect({0, 0, 40, 20}, {64, 64, 64, 255});
        l.pixels.fillRect({20, 0, 20, 20}, {128, 128, 128, 255});
        img::RetouchSettings rs{.kind = img::RetouchKind::Sharpen, .strength = 1, .protectDetail = false};
        img::RetouchStroke st(l, b, rs, clip);
        st.begin(20, 10, 1);
        CHECK(l.pixels.pixel(20, 10).r > 128 && l.pixels.pixel(19, 10).r < 64);
        // Avec protection : l'écart d'un passage reste sous 6 niveaux
        img::Layer m;
        m.pixels.fillRect({0, 0, 40, 20}, {64, 64, 64, 255});
        m.pixels.fillRect({20, 0, 20, 20}, {128, 128, 128, 255});
        rs.protectDetail = true;
        img::RetouchStroke sp(m, b, rs, clip);
        sp.begin(20, 10, 1);
        CHECK(m.pixels.pixel(20, 10).r > 128 && m.pixels.pixel(20, 10).r <= 134);
    }
    {
        // Doigt : le noir est tiré dans le blanc
        img::Layer l = make();
        img::RetouchSettings rs{.kind = img::RetouchKind::Smudge, .strength = 0.8f};
        img::RetouchStroke st(l, b, rs, clip);
        st.begin(14, 10, 1);
        st.lineTo(30, 10, 1);
        CHECK(l.pixels.pixel(25, 10).r < 200);
        // Peinture au doigt : part de la couleur de premier plan
        img::Layer f = make();
        rs.fingerPainting = true;
        rs.finger = {255, 0, 0, 255};
        img::RetouchStroke sf(f, b, rs, clip);
        sf.begin(30, 10, 1);
        CHECK(f.pixels.pixel(30, 10).g < 128 && f.pixels.pixel(30, 10).r > 200);
    }
    {
        // Remplacement de couleur : le gris (dans la tolérance) prend la teinte du premier plan, le noir reste
        img::Layer l = make();
        l.pixels.fillRect({20, 0, 20, 20}, {128, 128, 128, 255});
        img::RetouchSettings rs{.kind = img::RetouchKind::ColorReplace, .mode = img::BlendMode::Color, .finger = {0, 0, 255, 255}};
        rs.limits = img::ReplaceLimits::Discontiguous;
        img::RetouchStroke st(l, b, rs, clip);
        st.begin(25, 10, 1);
        CHECK(l.pixels.pixel(25, 10).b > l.pixels.pixel(25, 10).r + 20);
        // Contiguës : seule la zone reliée au centre change
        img::Layer c = make();
        c.pixels.fillRect({20, 0, 20, 20}, {128, 128, 128, 255});
        c.pixels.fillRect({24, 0, 1, 20}, {0, 0, 0, 255});
        rs.limits = img::ReplaceLimits::Contiguous;
        img::RetouchStroke sc(c, b, rs, clip);
        sc.begin(27, 10, 1);
        CHECK(c.pixels.pixel(27, 10).b > c.pixels.pixel(27, 10).r && c.pixels.pixel(23, 10).r == 128);
    }
    {
        // Gomme d'arrière-plan : le vert échantillonné s'efface, le bleu (hors tolérance) reste ; un pixel mêlé
        // garde la part qui n'est pas la couleur échantillonnée (décontamination)
        img::Layer l = make();
        l.pixels.fillRect({0, 0, 25, 20}, {51, 153, 51, 255});
        l.pixels.fillRect({25, 0, 15, 20}, {26, 26, 128, 255});
        img::BrushSettings hard = b;
        hard.hardness = 1;
        img::RetouchSettings rs{.kind = img::RetouchKind::BackgroundErase};
        rs.tolerance = 0.5f;
        img::RetouchStroke st(l, hard, rs, clip);
        st.begin(22, 10, 1);
        CHECK(l.pixels.pixel(22, 10).a == 0 && l.pixels.pixel(27, 10).a == 255);
        CHECK(img::gradedWeightForTest(0.0f, 0.5f) == 1.0f && img::gradedWeightForTest(0.5f, 0.5f) == 0.0f);
        // « Protéger la couleur de premier plan » : premier plan = couleur échantillonnée, rien n'est effacé
        img::Layer p = make();
        p.pixels.fillRect({0, 0, 40, 20}, {51, 153, 51, 255});
        rs.protectForeground = true;
        rs.finger = {51, 153, 51, 255};
        img::RetouchStroke sp(p, hard, rs, clip);
        sp.begin(20, 10, 1);
        CHECK(p.pixels.pixel(20, 10).a == 255);
        // Rechercher les contours (PhotoCraft #18062) : derrière un contour peu marqué, la gomme garde nettement plus que
        // Contiguës ; la première colonne après le contour, pas plus
        const auto blocks = [](img::ReplaceLimits limits, float tol) {
            img::Layer k;
            k.pixels.fillRect({0, 0, 100, 60}, {200, 40, 40, 255});
            k.pixels.fillRect({100, 0, 100, 60}, {200, 60, 40, 255});
            img::BrushSettings tip;
            tip.size = 40;
            tip.hardness = 1;
            tip.spacing = 0.25f;
            img::RetouchSettings e{.kind = img::RetouchKind::BackgroundErase};
            e.tolerance = tol;
            e.limits = limits;
            img::RetouchStroke st(k, tip, e, {0, 0, 200, 60});
            st.begin(90, 30, 1);
            return k;
        };
        for (float tol : {0.2f, 0.5f, 1.0f}) {
            const img::Layer fe = blocks(img::ReplaceLimits::FindEdges, tol), co = blocks(img::ReplaceLimits::Contiguous, tol);
            CHECK(fe.pixels.pixel(100, 30).a <= co.pixels.pixel(100, 30).a);
            for (int x = 101; x < 106; ++x) CHECK(fe.pixels.pixel(x, 30).a >= co.pixels.pixel(x, 30).a + 60);
            CHECK(fe.pixels.pixel(99, 30).a + 5 >= co.pixels.pixel(99, 30).a);
        }
    }
    {
        // Œil rouge : la pupille rouge devient sombre et neutre, l'iris brun et le reflet blanc restent
        img::Layer l;
        l.pixels.fillRect({0, 0, 40, 40}, {97, 71, 41, 255});
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x)
                if (std::hypot(x - 20.0, y - 20.0) <= 10) l.pixels.fillRect({x, y, 1, 1}, {242, 26, 26, 255});
        l.pixels.fillRect({20, 20, 1, 1}, {255, 255, 255, 255});
        CHECK(!img::redEye(l, {0, 0, 40, 40}, 20, 20, 50, 50).empty());
        const img::Rgba8 p = l.pixels.pixel(16, 20);
        CHECK(p.r == p.g && p.g == p.b && p.r < 40); // gris neutre et sombre
        CHECK(l.pixels.pixel(2, 2).r == 97 && l.pixels.pixel(20, 20).r == 255);
        // Aucun rouge près du clic : rien
        img::Layer g;
        g.pixels.fillRect({0, 0, 40, 40}, {97, 71, 41, 255});
        CHECK(img::redEye(g, {0, 0, 40, 40}, 20, 20, 50, 50).empty());
        // Rectangle tracé autour de l'œil : recherche limitée au rectangle, quelle que soit la taille de la pupille
        img::Layer big;
        big.pixels.fillRect({0, 0, 400, 200}, {97, 71, 41, 255});
        big.pixels.fillRect({300, 80, 40, 40}, {242, 26, 26, 255});
        CHECK(img::redEye(big, {0, 0, 400, 200}, 0, 0, 50, 50, {}, false, {290, 70, 60, 60}).contains(320, 100));
        CHECK(big.pixels.pixel(320, 100).r < 150);
        // Portrait de référence (redeye_neutral_result_tests.rs) : pupille (210, 40, 40) de 18 px dans un œil blanc
        const auto portrait = [](img::Rgba8 pupil) {
            img::Layer f;
            f.pixels.fillRect({0, 0, 800, 600}, {200, 150, 120, 255});
            for (int y = 150; y < 250; ++y)
                for (int x = 150; x < 250; ++x) {
                    const double d = std::hypot(x - 200.0, y - 200.0);
                    if (d <= 40) f.pixels.fillRect({x, y, 1, 1}, d <= 18 ? pupil : img::Rgba8{255, 255, 255, 255});
                }
            f.pixels.fillRect({204, 192, 4, 4}, {255, 255, 255, 255});
            return f;
        };
        img::Layer f = portrait({210, 40, 40, 255});
        img::redEye(f, {0, 0, 800, 600}, 200, 200, 50, 50);
        const int expected[9][2] = {{182, 66}, {186, 51}, {190, 35}, {194, 24}, {198, 20}, {202, 21}, {206, 29}, {210, 43}, {214, 57}};
        for (const auto& [x, v] : expected) {
            const img::Rgba8 c = f.pixels.pixel(x, 200);
            CHECK(std::abs(c.r - v) <= 15 && c.r == c.g && c.g == c.b);
        }
        CHECK(f.pixels.pixel(225, 200).r == 255 && f.pixels.pixel(205, 193).r == 255 && f.pixels.pixel(300, 300).r == 200);
        // Assombrir 0 % : rien ; peau seule : un peu désaturée ; traînée rouge trop longue : rien
        img::Layer z = portrait({210, 40, 40, 255});
        CHECK(img::redEye(z, {0, 0, 800, 600}, 200, 200, 50, 0).empty());
        CHECK(!img::redEye(z, {0, 0, 800, 600}, 500, 400, 50, 50).empty());
        CHECK(z.pixels.pixel(500, 400).r == 170 && z.pixels.pixel(500, 400).b == 152 && z.pixels.pixel(600, 400).r == 200);
        img::Layer streak;
        streak.pixels.fillRect({0, 0, 400, 400}, {120, 120, 120, 255});
        streak.pixels.fillRect({180, 198, 40, 4}, {240, 20, 20, 255});
        CHECK(img::redEye(streak, {0, 0, 400, 400}, 200, 200, 50, 50).empty());
        // Un rectangle qui ne contient pas de rouge ne fait rien
        CHECK(img::redEye(big, {0, 0, 400, 200}, 0, 0, 100, 50, {}, false, {10, 10, 60, 60}).empty());
        // Pupille sous une paupière de peau rosée éclairée au flash (PhotoCraft #25049) : la peau passe le test du rouge, la
        // pupille qui la touche est corrigée et la peau reste, même une plaque plus rouge juste au-dessus
        for (const bool patch : {false, true}) {
            const img::Rgba8 skin{225, 160, 150, 255}, red{210, 40, 40, 255};
            img::Layer eye;
            eye.pixels.fillRect({0, 0, 800, 600}, skin);
            if (patch) eye.pixels.fillRect({194, 138, 12, 4}, {225, 150, 140, 255});
            for (int y = 142; y < 300; ++y)
                for (int x = 0; x < 400; ++x) {
                    const double d = std::hypot(x + 0.5 - 200, y + 0.5 - 150);
                    if (d < 40) eye.pixels.fillRect({x, y, 1, 1}, d < 16 ? red : d < 30 ? img::Rgba8{110, 75, 50, 255} : img::Rgba8{235, 235, 230, 255});
                }
            const img::Layer before = eye;
            CHECK(!img::redEye(eye, {0, 0, 800, 600}, 200, 150, 50, 50).empty());
            bool same = true, dark = true;
            for (int y = 100; y < 200; ++y)
                for (int x = 150; x < 250; ++x) {
                    const img::Rgba8 b0 = before.pixels.pixel(x, y), a0 = eye.pixels.pixel(x, y);
                    const bool wasRed = b0.r == 210 && b0.g == 40;
                    if (wasRed) dark = dark && a0.r < 210 && a0.r == a0.g;
                    else same = same && a0.r == b0.r && a0.g == b0.g && a0.b == b0.b;
                }
            CHECK(dark && same);
            CHECK(img::redEye(eye, {0, 0, 800, 600}, 200, 150, 50, 50).empty()); // plus de rouge : rien au second clic
        }
    }
    {
        // Densité − : plafonnée par l'exposition, sans cumul dans un même trait
        img::Layer l;
        l.pixels.fillRect({0, 0, 40, 20}, {128, 128, 128, 255});
        img::RetouchSettings rs{.kind = img::RetouchKind::Dodge};
        img::RetouchStroke st(l, b, rs, clip);
        st.begin(10, 10, 1);
        const uint8_t once = l.pixels.pixel(10, 10).r;
        st.lineTo(10.5f, 10, 1);
        st.lineTo(10, 10, 1);
        CHECK(once > 150 && l.pixels.pixel(10, 10).r == once);
        // Densité + assombrit ; la sélection limite le trait
        img::Layer k;
        k.pixels.fillRect({0, 0, 40, 20}, {128, 128, 128, 255});
        rs.kind = img::RetouchKind::Burn;
        img::RetouchStroke sb(k, b, rs, clip, img::Mask::rect(40, 20, {0, 0, 10, 20}));
        sb.begin(10, 10, 1);
        CHECK(k.pixels.pixel(8, 10).r < 110 && k.pixels.pixel(11, 10).r == 128);
    }
    {
        // Eponge : désature une couleur, garde l'alpha si les pixels transparents sont verrouillés
        img::Layer l;
        l.pixels.fillRect({0, 0, 40, 20}, {100, 25, 25, 128});
        img::RetouchSettings rs{.kind = img::RetouchKind::Sponge};
        b.flow = 1;
        img::RetouchStroke st(l, b, rs, clip, {}, true);
        st.begin(10, 10, 1);
        const img::Rgba8 p = l.pixels.pixel(10, 10);
        CHECK(p.a == 128 && p.r < 100 && p.g > 25);
    }
}

static void testHeal()
{
    // Membrane : une fonction linéaire est harmonique, la résolution la retrouve dans le trou
    const int w = 80, h = 60;
    std::vector<uint8_t> hole(static_cast<size_t>(w) * h);
    std::vector<float> truth(hole.size()), v(hole.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            hole[i] = std::hypot(x - 40.0, y - 30.0) < 20;
            truth[i] = 0.2f + 0.005f * x + 0.003f * y;
            v[i] = hole[i] ? 0.0f : truth[i];
        }
    img::solveMembrane(w, h, hole, v);
    float err = 0;
    for (size_t i = 0; i < v.size(); ++i) err = std::max(err, std::abs(v[i] - truth[i]));
    CHECK(err < 2e-3f);
    // Correcteur : une texture sombre clonée sur un fond clair prend la clarté du fond, garde son motif
    img::Layer layer;
    layer.pixels.fillRect({0, 0, 100, 60}, {200, 200, 200, 255});
    img::Plane before = layer;
    img::Plane cov;
    cov.pixels.fillRect({60, 20, 20, 20}, {255, 255, 255, 255});
    const auto source = [](int x, int y) {
        const uint8_t v = static_cast<uint8_t>(((x + y) % 2) ? 70 : 50);
        return img::Rgba8{v, v, v, 255};
    };
    CHECK(!img::healStroke(layer, before, cov, source, img::BlendMode::Normal, false, false, {0, 0, 100, 60}).empty());
    const int a = layer.pixels.pixel(70, 30).r, b = layer.pixels.pixel(71, 30).r;
    CHECK(std::abs((a + b) / 2 - 200) <= 6 && std::abs(a - b) >= 15);
    // Correcteur localisé : une tache sur un fond uni disparaît, par proximité comme par création de texture
    for (img::SpotType type : {img::SpotType::ContentAware, img::SpotType::ProximityMatch, img::SpotType::CreateTexture}) {
        img::Layer spot;
        spot.pixels.fillRect({0, 0, 200, 200}, {150, 150, 150, 255});
        spot.pixels.fillRect({96, 96, 8, 8}, {10, 10, 10, 255});
        img::Plane sb = spot;
        img::Plane sc;
        sc.pixels.fillRect({92, 92, 16, 16}, {255, 255, 255, 255});
        const auto read = [&sb](int x, int y) { return sb.pixelAt(x, y); };
        img::spotHeal(spot, sb, sc, read, type, 16, img::BlendMode::Normal, false, false, {0, 0, 200, 200});
        CHECK(std::abs(spot.pixels.pixel(100, 100).r - 150) <= 4);
    }
    CHECK((img::samplingWindow({100, 100, 10, 10}, {0, 0, 1000, 1000}) == img::Rect{5, 5, 200, 200}));
    // Pièce : la tache sélectionnée, glissée sur le fond, prend la texture et la couleur du fond
    {
        img::Layer pl;
        pl.pixels.fillRect({0, 0, 120, 80}, {90, 140, 90, 255});
        pl.pixels.fillRect({20, 30, 10, 10}, {250, 20, 20, 255});
        const img::Mask sel = img::Mask::rect(120, 80, {16, 26, 18, 18});
        CHECK(!img::patchSelection(pl, sel, {0, 0, 120, 80}, 50, 0, false, false).empty());
        const img::Rgba8 q = pl.pixels.pixel(25, 35);
        CHECK(std::abs(q.r - 90) <= 4 && std::abs(q.g - 140) <= 4);
        // Glissée hors de la zone de travail : rien
        CHECK(img::patchSelection(pl, sel, {0, 0, 120, 80}, 200, 0, false, false).empty());
        // Destination : la tache est dupliquée là où la sélection est glissée, fondue dans le fond
        img::Layer dl;
        dl.pixels.fillRect({0, 0, 120, 80}, {90, 140, 90, 255});
        dl.pixels.fillRect({20, 30, 10, 10}, {250, 20, 20, 255});
        img::patchSelection(dl, sel, {0, 0, 120, 80}, 50, 0, true, false);
        CHECK(dl.pixels.pixel(75, 35).r > 180 && dl.pixels.pixel(25, 35).r == 250);
    }
    // Remplir › Contenu pris en compte : la tache sélectionnée prend la couleur du fond
    {
        img::Layer cl;
        cl.pixels.fillRect({0, 0, 120, 80}, {60, 90, 200, 255});
        cl.pixels.fillRect({50, 30, 12, 12}, {255, 255, 0, 255});
        const img::Mask sel = img::Mask::rect(120, 80, {48, 28, 16, 16});
        CHECK(!img::contentAwareFill(cl, sel, {0, 0, 120, 80}, img::BlendMode::Normal, 1, false).empty());
        const img::Rgba8 q = cl.pixels.pixel(56, 36);
        CHECK(std::abs(q.r - 60) <= 3 && std::abs(q.b - 200) <= 3);
    }
    // « Remplacer » : la source telle quelle
    img::Layer r;
    r.pixels.fillRect({0, 0, 100, 60}, {200, 200, 200, 255});
    img::Plane rb = r;
    img::healStroke(r, rb, cov, source, img::BlendMode::Normal, true, false, {0, 0, 100, 60});
    CHECK(r.pixels.pixel(70, 30).r == 50 || r.pixels.pixel(70, 30).r == 70);
}

static void testInpaint()
{
    // Contenu pris en compte : des rayures verticales continuent à travers le trou
    const int w = 96, h = 64;
    std::vector<float> im(static_cast<size_t>(w) * h * 3);
    std::vector<uint8_t> hole(static_cast<size_t>(w) * h, 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const float v = (x / 4) % 2 ? 0.9f : 0.1f;
            for (int c = 0; c < 3; ++c) im[(static_cast<size_t>(y) * w + x) * 3 + c] = v;
            hole[static_cast<size_t>(y) * w + x] = x >= 40 && x < 56 && y >= 24 && y < 40;
        }
    std::vector<float> truth = im;
    for (size_t i = 0; i < hole.size(); ++i)
        if (hole[i]) im[i * 3] = im[i * 3 + 1] = im[i * 3 + 2] = 0.5f;
    const std::vector<float> out = img::completeContent(w, h, 3, im, hole);
    CHECK(out.size() == im.size());
    // Le motif est retrouvé, dans sa phase
    int near = 0, total = 0;
    for (size_t i = 0; i < hole.size(); ++i) {
        if (!hole[i]) continue;
        ++total;
        if (std::abs(out[i * 3] - truth[i * 3]) < 0.15f) ++near;
    }
    CHECK(near * 10 >= total * 8);
    // Rien à recopier : vide
    std::vector<uint8_t> all(static_cast<size_t>(w) * h, 1);
    CHECK(img::completeContent(w, h, 3, im, all).empty());
}

static void testRemoveStrokes()
{
    // Outil Retirer : plusieurs traits d'un coup, un trait soustrait, la sélection (PhotoCraft #12543, #17078)
    const auto scene = [] {
        img::Plane p;
        p.pixels.fillRect({0, 0, 120, 80}, {200, 180, 120, 255});
        p.pixels.fillRect({30, 30, 10, 10}, {20, 20, 20, 255});
        p.pixels.fillRect({80, 30, 10, 10}, {20, 20, 20, 255});
        return p;
    };
    const auto area = [](img::Rect r, bool subtract) {
        img::RemoveArea a;
        a.mask.pixels.fillRect(r, {255, 255, 255, 255});
        a.subtract = subtract;
        return a;
    };
    const img::Rect canvas{0, 0, 120, 80};
    const auto dark = [](const img::Plane& p, int x) { return p.pixels.pixel(x, 35).r < 60; };
    std::vector<img::RemoveArea> strokes;
    strokes.push_back(area({25, 25, 20, 20}, false));
    strokes.push_back(area({75, 25, 20, 20}, false));
    img::Plane both = scene(), one = scene(), chosen = scene();
    const auto result = [&](img::Plane& p, const std::vector<img::RemoveArea>& list, const img::Mask& selection) {
        const img::Plane before = p;
        return img::removeStrokes(p, list, [&](int x, int y) { return before.pixels.pixel(x, y); }, selection, false, canvas);
    };
    result(both, strokes, {});
    CHECK(!dark(both, 35) && !dark(both, 85) && both.pixels.pixel(5, 5) == (img::Rgba8{200, 180, 120, 255}));
    strokes.push_back(area({75, 25, 20, 20}, true));
    result(one, strokes, {});
    CHECK(!dark(one, 35) && dark(one, 85));
    strokes.pop_back();
    result(chosen, strokes, img::Mask::rect(120, 80, {0, 0, 60, 80})); // hors de la sélection, rien ne bouge
    CHECK(!dark(chosen, 35) && dark(chosen, 85));
}

static void testContentMove()
{
    // Valeurs mesurées de PhotoCraft (content_aware_move_color_tests.rs, patch_content_aware_fill_tests.rs)
    const auto checker = [](int x, int y) { return (((x - 100) / 10 + (y - 100) / 10) % 2 == 0) ? 60 : 200; };
    const auto near = [](img::Rgba8 p, int r, int g, int b, int tol) { return std::abs(p.r - r) <= tol && std::abs(p.g - g) <= tol && std::abs(p.b - b) <= tol; };
    const auto board = [&](img::Plane& l) {
        for (int y = 100; y < 180; y += 10)
            for (int x = 100; x < 180; x += 10) {
                const uint8_t v = static_cast<uint8_t>(checker(x, y));
                l.pixels.fillRect({x, y, 10, 10}, {v, v, v, 255});
            }
    };
    const img::Rect canvas{0, 0, 800, 600};
    img::Layer green;
    green.pixels.fillRect({0, 0, 400, 600}, {128, 128, 128, 255});
    green.pixels.fillRect({400, 0, 400, 600}, {40, 160, 60, 255});
    board(green);
    const img::Mask sel = img::Mask::rect(800, 600, {120, 120, 40, 40});
    const std::pair<int, int> middle[] = {{590, 200}, {595, 200}, {600, 60}, {605, 60}, {610, 200}};
    for (const int color : {0, 10}) {
        img::Layer l = green;
        CHECK(!img::contentAwareMove(l, sel, canvas, {.dx = 460, .dy = 280, .extend = color == 0, .structure = 4, .color = color}, false).empty());
        for (const auto& [x, v] : middle) CHECK(near(l.pixels.pixel(x, 420), v, v, v, color == 0 ? 0 : 5));
        // La bande du bord prend 8 % du contenu par pixel de profondeur
        const img::Rgba8 a = l.pixels.pixel(585, 420), b = l.pixels.pixel(615, 420);
        CHECK(color == 0 ? near(a, 58, 78, 61, 20) && near(b, 143, 182, 149, 20) : near(a, 55, 86, 60, 20) && near(b, 134, 181, 142, 20));
        // Déplacement : l'ancienne place est refaite ; Extension : elle reste
        CHECK((l.pixels.pixel(125, 125).r == checker(125, 125)) || color != 0);
    }
    // Dégradé de gris : Couleur 5 laisse le milieu, Couleur 10 l'éclaircit de l'écart des entourages
    img::Layer ramp;
    for (int x = 0; x < 640; x += 10) {
        const uint8_t v = static_cast<uint8_t>(std::lround(40 + 180.0 * x / 790));
        ramp.pixels.fillRect({x, 0, 10, 460}, {v, v, v, 255});
    }
    board(ramp);
    const img::Mask rampSel = img::Mask::rect(640, 460, {120, 120, 40, 40});
    for (const int color : {5, 10}) {
        img::Layer l = ramp;
        img::contentAwareMove(l, rampSel, {0, 0, 640, 460}, {.dx = 460, .dy = 280, .extend = true, .color = color}, false);
        const int light = l.pixels.pixel(590, 420).r, dark = l.pixels.pixel(600, 420).r;
        CHECK(color == 5 ? light == 200 && dark == 60 : light >= 230 && light <= 252 && dark >= 90 && dark <= 112);
    }
    // Largeur de la bande selon Structure
    CHECK(img::contentMoveBand(4, 60) == 6 && img::contentMoveBand(7, 600) == 6 && img::contentMoveBand(2, 100) == 18 && img::contentMoveBand(1, 100) == 30 &&
          img::contentMoveBand(1, 10) == 12 && img::contentMoveBand(1, 1000) == 128);
    // Sortir en partie de l'image : ce qui dépasse est perdu ; tout à fait : rien ne se fait
    img::Layer edge = green;
    const img::Rect part = img::contentAwareMove(edge, sel, canvas, {.dx = 660, .dy = 0, .extend = true}, false);
    CHECK(!part.empty() && part.right() <= 800 && edge.pixels.pixel(795, 135).r == green.pixels.pixel(135, 135).r);
    CHECK(img::contentAwareMove(edge, sel, canvas, {.dx = 900, .dy = 0}, false).empty());
    // Pièce selon le contenu : la tache disparaît dans le gris, sans le damier visé, à toute Couleur
    img::Layer spot = green;
    spot.pixels.fillRect({190, 390, 20, 20}, {0, 0, 0, 255});
    for (const int color : {0, 5, 10}) {
        img::Layer l = spot;
        CHECK(!img::patchFromContent(l, img::Mask::rect(800, 600, {180, 380, 40, 40}), canvas, color, false).empty());
        bool gray = true;
        for (int x = 182; x < 218; ++x) gray = gray && near(l.pixels.pixel(x, 400), 128, 128, 128, 3);
        CHECK(gray);
    }
    // Adaptation des couleurs : mêmes limites que PhotoCraft
    const img::ColorFit c10 = img::ColorFit::amount(10), c0 = img::ColorFit::amount(0);
    CHECK(std::abs(c10.gainLo - 0.67f) < 1e-4f && std::abs(c10.gainHi - 1.5f) < 1e-4f && std::abs(c10.bias - 0.4f) < 1e-4f && c0.bias == 0.04f);
    // Un pixel interdit n'est jamais recopié : le rouge de droite ne revient pas dans le trou
    const int w = 60, h = 30;
    std::vector<float> im(static_cast<size_t>(w) * h * 3, 0.5f);
    std::vector<uint8_t> hole(static_cast<size_t>(w) * h, 0), source(hole.size(), 1);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            hole[i] = x >= 30 && x < 40 && y >= 10 && y < 20;
            if (x < 40) continue;
            source[i] = 0;
            im[i * 3] = 1, im[i * 3 + 1] = im[i * 3 + 2] = 0;
        }
    const std::vector<float> out = img::fillFromContent(w, h, 3, im, hole, img::ColorFit{}, 1, &source);
    bool clean = true;
    for (size_t i = 0; i < hole.size(); ++i) clean = clean && (!hole[i] || std::abs(out[i * 3] - 0.5f) < 0.01f);
    CHECK(clean);
}

static void testScripts()
{
    // Supprimer tous les calques vides : un calque vide, un groupe vide, un calque masqué vide gardé
    img::Document d(20, 20);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
    d.addLayer("vide");
    const int g = d.addGroup("groupe");
    (void)g;
    d.addLayer("dans le groupe"); // vide, dans le groupe
    CHECK(d.validTree());
    const int before = d.layerCount();
    const int removed = img::deleteEmptyLayers(d);
    CHECK(removed >= 2);
    CHECK(d.layerCount() == before - removed);
    CHECK(d.layer(0).name == "fond");
    // La pile garde toujours un calque
    img::Document e(10, 10);
    e.addLayer("seul");
    CHECK(img::deleteEmptyLayers(e) == 0 && e.layerCount() == 1);
    // Aplatir tous les masques : le masque activé est appliqué, le désactivé reste
    img::Document m(10, 10);
    m.addLayer("a");
    m.layer(0).pixels.fillRect({0, 0, 10, 10}, {0, 0, 255, 255});
    m.layer(0).mask = img::maskFromSelection(img::Mask::rect(10, 10, {0, 0, 5, 10}), true);
    m.addLayer("b");
    m.layer(1).pixels.fillRect({0, 0, 10, 10}, {0, 255, 0, 255});
    m.layer(1).mask = img::maskFromSelection(img::Mask::rect(10, 10, {0, 0, 5, 10}), true);
    m.layer(1).mask->enabled = false;
    CHECK(img::flattenAllMasks(m) == 1);
    CHECK(!m.layer(0).mask && m.layer(0).pixels.pixel(7, 5).a == 0 && m.layer(0).pixels.pixel(2, 5).a == 255);
    CHECK(m.layer(1).mask.has_value());
}

static void testHistogram()
{
    // Deux pixels opaques (rouge, gris 100), un transparent, un hors sélection
    const uint8_t px[] = {255, 0, 0, 255, 100, 100, 100, 255, 0, 0, 0, 0, 50, 50, 50, 255};
    const uint8_t cover[] = {255, 255, 255, 0};
    img::Histogram h;
    img::addToHistogram(h, px, 4, cover);
    CHECK(h.pixels == 3);
    CHECK(h.channel(img::HistChannel::Red)[255] == 1 && h.channel(img::HistChannel::Red)[100] == 1);
    CHECK(h.channel(img::HistChannel::Rgb)[85] == 1 && h.channel(img::HistChannel::Rgb)[100] == 1);
    CHECK(h.channel(img::HistChannel::Luminosity)[77] == 1);
    const img::HistogramStats s = img::histogramStats(h.channel(img::HistChannel::Red), 100, 100);
    CHECK(std::abs(s.mean - 177.5) < 1e-9 && s.count == 1 && std::abs(s.percentile - 50) < 1e-9);
    CHECK(std::abs(s.stdDev - 77.5) < 1e-9 && s.median == 100);
    // Dans le format du document : encres (255 : pas d'encre), Lab, gris 16 bits, RVB 32 bits codé en sRVB
    img::DocumentColor c;
    c.format = {img::ColorMode::Cmyk, img::SampleType::U8};
    img::Histogram ink;
    const float cmyk[] = {0.2f, 0.4f, 0.6f, 0.8f, 1, 0, 0, 0, 0, 0, 1, 1, 1, 1, 1};
    const uint8_t two[] = {255, 255, 0};
    img::addToHistogram(ink, c, cmyk, 3, two);
    CHECK(ink.pixels == 2 && ink.bins[1][204] == 1 && ink.bins[2][153] == 1 && ink.bins[3][102] == 1 && ink.bins[5][51] == 1 && ink.bins[0][128] == 1);
    c.format = {img::ColorMode::Lab, img::SampleType::U16};
    img::Histogram lab;
    const float one[] = {0.5f, 128 / 255.f, 1.f, 1.f};
    img::addToHistogram(lab, c, one, 1);
    CHECK(lab.bins[0][128] == 1 && lab.bins[1][128] == 1 && lab.bins[2][255] == 1);
    c.format = {img::ColorMode::Grayscale, img::SampleType::U16};
    img::Histogram gray;
    const float g[] = {0.2f, 1.f};
    img::addToHistogram(gray, c, g, 1);
    CHECK(gray.bins[0][51] == 1 && gray.bins[4][51] == 1);
    c.format = {img::ColorMode::Rgb, img::SampleType::F32};
    img::Histogram light;
    const float l[] = {img::srgbToLinear(0.4f), 3.f, -1.f, 1.f};
    img::addToHistogram(light, c, l, 1);
    CHECK(light.bins[1][102] == 1 && light.bins[2][255] == 1 && light.bins[3][0] == 1);
}

// Valeurs montrées par les panneaux Informations et Couleur, alertes du sélecteur
static void testReadout()
{
    const auto near = [](float a, float b, float e = 1e-4f) { return std::abs(a - b) <= e; };
    // Web : chaque couche au multiple de 51 le plus proche ; rien à dire d'une couleur Web
    CHECK(img::webSafe({0.5f, 0.1f, 0.95f}) == (std::array<float, 3>{0.6f, 0.2f, 1.f}) || near(img::webSafe({0.5f, 0.1f, 0.95f})[2], 1.f));
    CHECK(!img::notWebSafe({0.2f, 0.4f, 1.f}) && img::notWebSafe({0.21f, 0.4f, 1.f}));
    // Un gris moyen s'imprime, un bleu pur non : la couleur proche, elle, s'imprime
    CHECK(!img::printableWarning({0.5f, 0.5f, 0.5f}, nullptr));
    const auto blue = img::printableWarning({0, 0, 1}, nullptr);
    CHECK(blue && !img::nearestPrintable(*blue, nullptr, 6.f));
    const img::Readout rgb = img::readoutOfRgb({0, 0, 1}, 0.5f);
    CHECK(!rgb.printable && rgb.alpha == 0.5f && near(rgb.gray, 0.11f) && rgb.lab == img::srgbToLab({0, 0, 1}));
    // Les valeurs gardées telles quelles : encres, Lab, gris, lumière linéaire
    img::DocumentColor c;
    c.format = {img::ColorMode::Cmyk, img::SampleType::U16};
    const float cmyk[] = {0.1f, 0.9f, 0.3f, 0.7f, 1.f};
    const img::Readout ink = img::readoutOf(c, cmyk);
    CHECK(ink.cmyk == (std::array<float, 4>{0.1f, 0.9f, 0.3f, 0.7f}) && ink.printable && ink.rgb == img::cmykToRgb({0.1f, 0.9f, 0.3f, 0.7f}));
    c.format = {img::ColorMode::Lab, img::SampleType::F32};
    const float lab[] = {0.4f, 138 / 255.f, 98 / 255.f, 1.f};
    const img::Readout l = img::readoutOf(c, lab);
    CHECK(near(l.lab[0], 40) && near(l.lab[1], 10, 1e-3f) && near(l.lab[2], -30, 1e-3f));
    c.format = {img::ColorMode::Rgb, img::SampleType::F32};
    const float light[] = {2.f, img::srgbToLinear(0.5f), 0.f, 1.f};
    const img::Readout f = img::readoutOf(c, light);
    CHECK(f.linear[0] == 2.f && f.rgb[0] == 1.f && near(f.rgb[1], 0.5f));
    c.format = {img::ColorMode::Duotone, img::SampleType::U8};
    auto tone = std::make_shared<img::Duotone>();
    tone->inks.push_back({"Rouge", {1, 0, 0}});
    c.duotone = tone;
    const float dark[] = {0.25f, 1.f};
    const img::Readout d = img::readoutOf(c, dark);
    CHECK(near(d.gray, 0.25f) && d.rgb == tone->render(0.25f));
    // Moyenne pesée par l'alpha ; rien si tout est transparent
    c = {};
    const float pair[] = {1, 0, 0, 1, 0, 0, 1, 0.25f, 0, 1, 0, 0};
    const auto mean = img::averageReadout(c, pair, 3);
    CHECK(mean && near(mean->rgb[0], 0.8f) && near(mean->rgb[2], 0.2f) && mean->rgb[1] == 0 && near(mean->alpha, 1.25f / 3));
    CHECK(!img::averageReadout(c, pair + 8, 1));
}

static void testGradientPresets()
{
    const auto groups = img::builtinGradients();
    CHECK(groups.size() == 12 && groups[0].items.size() == 3 && groups[1].items.size() == 32);
    // « Premier plan vers transparent » : couleur de premier plan, opacité de 1 à 0
    const img::GradientStops st = img::resolveGradient(groups[0].items[1], {1, 0, 0}, {0, 0, 1});
    const auto mid = img::sampleGradient(st, 0.5f);
    CHECK(mid[0] == 1 && mid[2] == 0 && std::abs(mid[3] - 0.5f) < 1e-6f);
    // Peint avec les arrêts : noir à gauche, blanc à droite, pixels prémultipliés
    img::Layer l;
    img::GradientOptions o;
    o.dither = false;
    o.stops = img::resolveGradient(groups[0].items[2], {}, {});
    img::fillGradient(l, {0, 0, 101, 1}, {0, 0}, {101, 0}, o, img::Mask{});
    uint8_t px[4];
    l.pixels.readRect({0, 0, 1, 1}, px, 4);
    CHECK(px[0] == 0 && px[3] == 255);
    l.pixels.readRect({100, 0, 1, 1}, px, 4);
    CHECK(px[0] == 251); // 99,5 / 101
    // Premier plan vers transparent, inversé : transparent à gauche
    o.stops = st;
    o.reverse = true;
    l = img::Layer{};
    img::fillGradient(l, {0, 0, 101, 1}, {0, 0}, {101, 0}, o, img::Mask{});
    l.pixels.readRect({0, 0, 1, 1}, px, 4);
    CHECK(px[3] <= 3);
    l.pixels.readRect({100, 0, 1, 1}, px, 4);
    CHECK(px[3] == 251 && std::abs(px[0] - px[3]) <= 1 && px[1] == 0);
    // Couche Gris (PhotoCraft #17542) : noir vers blanc en Lisse et Perceptive suit l'encre mesurée sur Photoshop ; rouge
    // vers bleu va d'un gris à l'autre sans plonger par le mélange RVB
    for (const auto& [method, ink] : {std::pair{img::GradientMethod::Smooth, std::array<float, 3>{82.0f, 61.2f, 23.5f}},
                                      std::pair{img::GradientMethod::Perceptual, std::array<float, 3>{84.3f, 61.2f, 20.0f}}}) {
        const img::GradientStops grey = img::grayToolGradient(groups[0].items[0], {0, 0, 0}, {1, 1, 1}, method);
        const float at[3] = {0.3f, 0.5f, 0.8f};
        for (int i = 0; i < 3; ++i) CHECK(std::abs(img::sampleGradient(grey, at[i])[0] - (1 - ink[i] / 100)) < 0.01f);
        const img::GradientStops rb = img::grayToolGradient(groups[0].items[0], {1, 0, 0}, {0, 0, 1}, method);
        for (float t = 0; t <= 1; t += 0.05f) {
            const auto c = img::sampleGradient(rb, t);
            CHECK(c[0] == c[1] && c[1] == c[2] && c[0] <= 0.2991f && c[0] >= 0.1139f);
        }
    }
    // Méthodes de l'outil (PhotoCraft #12004) : noir vers blanc tracé de x 100 à 700, rouge lu à x 100, 160… 700
    struct Measure {
        img::GradientMethod method;
        int r[11];
    };
    for (const Measure& m : {Measure{img::GradientMethod::Perceptual, {0, 1, 11, 35, 65, 98, 135, 171, 204, 233, 255}},
                             Measure{img::GradientMethod::Linear, {0, 71, 108, 138, 165, 187, 207, 223, 237, 248, 255}},
                             Measure{img::GradientMethod::Classic, {0, 16, 38, 65, 95, 127, 159, 189, 216, 238, 255}},
                             Measure{img::GradientMethod::Smooth, {0, 2, 17, 42, 70, 99, 129, 162, 196, 228, 255}},
                             Measure{img::GradientMethod::Stripes, {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0}}}) {
        o = {};
        o.dither = false;
        img::GradientPreset fgBg = groups[0].items[0];
        fgBg.smoothness = 1;
        o.stops = img::resolveGradient(fgBg, {0, 0, 0}, {1, 1, 1}, m.method);
        l = img::Layer{};
        img::fillGradient(l, {0, 0, 800, 1}, {100, 0}, {700, 0}, o, img::Mask{});
        for (int i = 0; i <= 10; ++i) {
            l.pixels.readRect({100 + 60 * i, 0, 1, 1}, px, 4);
            CHECK(std::abs(px[0] - m.r[i]) <= 2);
        }
        // Bandes : le noir tient jusqu'au bout du tracé, le blanc commence après
        l.pixels.readRect({701, 0, 1, 1}, px, 4);
        if (m.method == img::GradientMethod::Stripes) CHECK(px[0] == 255);
    }
}

static void testPatterns()
{
    const auto groups = img::builtinPatterns();
    CHECK(groups.size() == 2 && groups[0].items.size() == 4 && groups[1].items.size() == 3);
    const img::Pattern& checker = groups[0].items[0];
    CHECK(checker.valid() && checker.width == 16);
    // Damier : 0,8 et 1, répété depuis l'origine du document (coordonnées négatives comprises)
    CHECK(checker.at(0, 0).r == 204 && checker.at(8, 0).r == 255 && checker.at(16, 0).r == 204 && checker.at(-1, 0).r == 255);
    img::Layer l;
    img::fillPattern(l, {0, 0, 40, 4}, checker, img::Mask{}, {});
    CHECK(l.pixelAt(3, 1).r == 204 && l.pixelAt(10, 1).r == 255 && l.pixelAt(33, 1).r == 204 && l.pixelAt(33, 1).a == 255);
    // Sélection : seuls les pixels sélectionnés reçoivent le motif
    img::Layer m;
    img::fillPattern(m, {0, 0, 40, 4}, checker, img::Mask::rect(40, 4, {0, 0, 5, 4}), {});
    CHECK(m.pixelAt(2, 2).a == 255 && m.pixelAt(20, 2).a == 0);
}

static void testQuickSelect()
{
    // Graphe minimal : source → 0 → 1 → puits ; le goulot est l'arête du milieu
    {
        img::MaxFlowGraph g(2);
        g.addTerminal(0, 5, 0);
        g.addTerminal(1, 0, 5);
        g.addEdge(0, 1, 2, 0);
        CHECK(std::abs(g.maxflow() - 2) < 1e-6 && g.inSource(0) && !g.inSource(1));
    }
    // Transformée de distance
    {
        std::vector<bool> seeds(25, false);
        seeds[12] = true;
        const auto d = img::distanceTransform(seeds, 5, 5);
        CHECK(d[12] == 0 && std::abs(d[0] - std::sqrt(8.0f)) < 1e-5f && d[13] == 1);
    }
    // Carré rouge sur fond bleu (règles mesurées par PhotoCraft) : un clic de 30 px prend un carré de 100 px entier
    const int W = 400, H = 300;
    const auto sampler = [&](img::Rect r, std::vector<std::array<float, 4>>& out) {
        out.resize(static_cast<size_t>(r.w) * r.h);
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) {
                const int X = r.x + x, Y = r.y + y;
                const bool red = X >= 150 && X < 250 && Y >= 100 && Y < 200;
                out[static_cast<size_t>(y) * r.w + x] = red ? std::array<float, 4>{1, 0, 0, 1} : std::array<float, 4>{0, 0, 1, 1};
            }
    };
    const auto region = img::quickSelect(sampler, W, H, {{200.5f, 150.5f}}, 30);
    CHECK(region && region->bounds == (img::Rect{150, 100, 100, 100}));
    // Un clic dans une zone unie : à peu près le disque de la forme
    const auto flat = img::quickSelect(sampler, W, H, {{60.5f, 60.5f}}, 30);
    CHECK(flat && flat->bounds.w >= 30 && flat->bounds.w <= 34 && flat->bounds.h >= 30 && flat->bounds.h <= 34);
    // Mesures de Photoshop : un clic de 30 px prend un carré de 220 px, pas un de 240 px (document de 500 × 500)
    for (const int side : {220, 240}) {
        const auto big = [side](img::Rect r, std::vector<std::array<float, 4>>& out) {
            out.resize(static_cast<size_t>(r.w) * r.h);
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const int X = r.x + x, Y = r.y + y;
                    const bool red = X >= 100 && X < 100 + side && Y >= 100 && Y < 100 + side;
                    out[static_cast<size_t>(y) * r.w + x] = red ? std::array<float, 4>{1, 0, 0, 1} : std::array<float, 4>{0, 0, 1, 1};
                }
        };
        const float c = 100.5f + static_cast<float>(side) / 2;
        const auto got = img::quickSelect(big, 500, 500, {{c, c}}, 30);
        CHECK(got);
        if (got) CHECK((side == 220) == (got->bounds.w >= side - 1));
    }
}

static void testMagnetic()
{
    // Carré blanc de 100 à 200 sur fond noir : le bord gauche est à x = 100
    const int n = 300;
    std::vector<Rgba8> img(static_cast<size_t>(n) * n, Rgba8{0, 0, 0, 255});
    for (int y = 100; y < 200; ++y)
        for (int x = 100; x < 200; ++x) img[static_cast<size_t>(y) * n + static_cast<size_t>(x)] = {255, 255, 255, 255};
    int fetches = 0;
    EdgeTracer t({0, 0, n, n}, [&](Rect r, std::vector<Rgba8>& out) {
        ++fetches;
        out.resize(static_cast<size_t>(r.w) * static_cast<size_t>(r.h));
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x) out[static_cast<size_t>(y) * static_cast<size_t>(r.w) + static_cast<size_t>(x)] = img[static_cast<size_t>(r.y + y) * n + static_cast<size_t>(r.x + x)];
    });
    MagneticSettings s;
    // Un point d'ancrage posé à 6 px du bord se colle à son centre
    const Point2 a = t.snap({94, 150}, s);
    CHECK(std::abs(a.first - 100) <= 0.6 && std::abs(a.second - 150) <= 10);
    // Sans bord dans la largeur de détection, le point reste où il est
    const Point2 far = t.snap({40, 40}, s);
    CHECK(far.first == 40 && far.second == 40);
    // Le contour suit le bord même quand le pointeur passe à 6 px à côté
    const Point2 b = t.snap({94, 110}, s);
    const std::vector<Point2> path = t.trace(a, b, {{94, 140}, {95, 125}, {94, 112}}, s);
    CHECK(path.size() >= 2);
    for (const Point2& p : path) CHECK(std::abs(p.first - 100) <= 1.0);
    // Seuls les pixels autour du contour sont lus
    CHECK(t.cachedPixels() <= static_cast<size_t>(n) * n);
    CHECK(fetches > 0);
    // Simplification : une droite en escalier se réduit à ses extrémités
    const std::vector<Point2> stairs{{0, 0}, {1, 0.2}, {2, 0}, {3, 0.2}, {4, 0}};
    CHECK(simplifyPolyline(stairs, 0.5).size() == 2);
    CHECK(std::abs(polylineLength({{0, 0}, {3, 4}}) - 5) < 1e-9);
}

static void testArtHistory()
{
    // Espacement : taille × multiplicateur du style × (0,25 + 0,02 × Zone) ; Serré court, 20 px, Zone 50 : 8,75 px
    ArtHistorySettings s;
    s.size = 20;
    s.hardness = 1;
    const std::vector<ArtDab> dabs = placeArtDabs({{0, 0}, {87.5f, 0}}, s);
    CHECK(dabs.size() == 11);
    CHECK(std::abs(dabs[1].x - 8.75f) < 1e-3f && std::abs(dabs[1].radius - 7.0f) < 1e-3f);
    // Même graine : mêmes touches ; « Lâche moyen » les disperse autour du trait
    s.style = ArtStyle::LooseMedium;
    const std::vector<ArtDab> loose = placeArtDabs({{0, 0}, {200, 0}}, s);
    bool scattered = false;
    for (const ArtDab& d : loose) scattered |= std::abs(d.y) > 0.5f;
    CHECK(scattered);
    CHECK(placeArtDabs({{0, 0}, {200, 0}}, s)[3].y == loose[3].y);
    CHECK(!artStyleDone(ArtStyle::TightCurlLong) && artStyleDone(ArtStyle::Dab));

    // Peinture : la source rouge revient le long du trait sur un calque transparent
    Plane source;
    source.pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
    Plane target;
    const Mask none;
    s.style = ArtStyle::TightShort;
    {
        ArtHistoryStroke stroke(target, source, s, {0, 0, 100, 100}, none, false);
        stroke.begin(20, 50);
        CHECK(!stroke.add(80, 50).empty());
        CHECK(target.pixelAt(50, 50) == (Rgba8{255, 0, 0, 255}));
        CHECK(target.pixelAt(50, 10).a == 0);
        CHECK(stroke.dirty().contains(50, 50));
    }
    // Un clic sans mouvement pose une touche
    {
        Plane t2;
        ArtHistoryStroke stroke(t2, source, s, {0, 0, 100, 100}, none, false);
        stroke.begin(30, 30);
        CHECK(!stroke.finish().empty());
        CHECK(t2.pixelAt(30, 30).a == 255);
    }
    // Tolérance : là où le calque est déjà comme la source, rien ne change
    {
        Plane same;
        same.pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        s.tolerance = 0.5f;
        ArtHistoryStroke stroke(same, source, s, {0, 0, 100, 100}, none, false);
        stroke.begin(20, 50);
        CHECK(stroke.add(80, 50).empty());
        s.tolerance = 0;
    }
    // Pixels transparents verrouillés : un pixel transparent le reste
    {
        Plane half;
        half.pixels.fillRect({0, 0, 50, 100}, {0, 0, 255, 255});
        ArtHistoryStroke stroke(half, source, s, {0, 0, 100, 100}, none, true);
        stroke.begin(20, 50);
        stroke.add(80, 50);
        CHECK(half.pixelAt(70, 50).a == 0);
        CHECK(half.pixelAt(30, 50) == (Rgba8{255, 0, 0, 255}));
    }
}

static void testSelectionBrush()
{
    // Document 800 × 600, forme de 200 px nette (valeurs par défaut de l'outil)
    const Mask none;
    const Mask m = selectionBrushStroke(none, 800, 600, {{200, 300}, {600, 300}}, 200, 1, 1, false);
    CHECK(m.at(400, 300) == 255 && m.at(400, 450) == 0 && m.at(400, 395) == 255);
    // Soustraire retire le trait et garde le reste
    const Mask all = Mask::all(800, 600);
    const Mask sub = selectionBrushStroke(all, 800, 600, {{200, 300}, {600, 300}}, 200, 1, 1, true);
    CHECK(sub.at(400, 300) == 0 && sub.at(400, 450) == 255);
    // Opacité 50 % : à moitié sélectionné, puis le deuxième trait monte à 75 %
    const Mask half = selectionBrushStroke(none, 800, 600, {{200, 300}, {600, 300}}, 200, 1, 0.5f, false);
    CHECK(std::abs(half.at(400, 300) - 128) <= 1);
    const Mask more = selectionBrushStroke(half, 800, 600, {{200, 300}, {600, 300}}, 200, 1, 0.5f, false);
    CHECK(std::abs(more.at(400, 300) - 191) <= 2);
    // Une boucle qui finit près de son départ sélectionne aussi son intérieur (Ajouter seulement)
    const std::vector<PointF> loop{{100, 100}, {700, 100}, {700, 500}, {100, 500}, {100, 140}};
    CHECK(selectionBrushCloses(loop, 40));
    CHECK(!selectionBrushCloses({{100, 100}, {700, 100}, {700, 500}}, 40));
    const Mask filled = selectionBrushStroke(none, 800, 600, loop, 40, 1, 1, false);
    CHECK(filled.at(400, 300) == 255 && filled.at(20, 20) == 0);
    const Mask ring = selectionBrushStroke(all, 800, 600, loop, 40, 1, 1, true);
    CHECK(ring.at(400, 300) == 255 && ring.at(400, 100) == 0);
}

static void testPatternStampOptions()
{
    // Motif de quatre carrés, rouge, vert, bleu, blanc (PhotoCraft, pattern_stamp_*_tests.rs et pattern.rs)
    const Rgba8 red{255, 0, 0, 255}, green{0, 255, 0, 255}, blue{0, 0, 255, 255}, white{255, 255, 255, 255}, grey{128, 128, 128, 255};
    const auto quadrants = [&](int edge) {
        Pattern p;
        p.width = p.height = edge;
        for (int y = 0; y < edge; ++y)
            for (int x = 0; x < edge; ++x) {
                const Rgba8 c = y < edge / 2 ? (x < edge / 2 ? red : green) : (x < edge / 2 ? blue : white);
                p.rgba.insert(p.rgba.end(), {c.r, c.g, c.b, c.a});
            }
        return p;
    };
    // Origine d'un trait non aligné
    const int origins[][6] = {{20, 605, 455, 6, 16, 0}, {20, 500, 500, 11, 11, 0}, {20, 561, 503, 10, 8, 0}, {20, 450, 100, 1, 11, 0}, {30, 150, 500, 16, 26, 0}};
    for (const auto& o : origins) CHECK(patternStrokeOrigin(o[1], o[0]) == o[3] && patternStrokeOrigin(o[2], o[0]) == o[4]);
    // Échelle, angle : 200 %, puis 90° (x et y échangent leurs rôles)
    const PatternSampler twice(quadrants(4), {.scale = 2}), turned(quadrants(4), {.angle = 90});
    CHECK(twice.at(2, 1) == red && twice.at(6, 1) == green && twice.at(2, 6) == blue);
    CHECK(turned.at(0, 0) == green && turned.at(0, 3) == red && turned.at(3, 0) == white);
    // Réduit : la moyenne de ce que chaque pixel recouvre, sans moiré
    Pattern lines;
    lines.width = lines.height = 16;
    for (int i = 0; i < 256; ++i) {
        const uint8_t v = (i % 16 + i / 16) % 4 == 0 ? 0 : 255;
        lines.rgba.insert(lines.rgba.end(), {v, v, v, 255});
    }
    for (const double scale : {0.045, 0.011})
        for (const double angle : {0.0, 15.0, 45.0}) {
            const PatternSampler small(lines, {.x = 0.3, .y = 0.7, .scale = scale, .angle = angle});
            for (int y = 0; y < 64; y += 5)
                for (int x = 0; x < 64; ++x) CHECK(std::abs(small.at(x, y).r / 255.0 - 0.75) < 0.05 && small.at(x, y).a == 255);
        }
    // Impressionniste : un disque plein, de la couleur du pixel du motif en haut à gauche de son centre
    const auto stamp = [&](std::vector<std::pair<float, float>> points, const PatternPlacement& place, float opacity, BlendMode mode, const Mask& sel) {
        Plane p;
        p.pixels.fillRect({0, 0, 800, 600}, grey);
        BrushSettings b{.size = 40, .hardness = 1, .opacity = opacity, .spacing = 0.25f, .mode = mode};
        BrushStroke s(p, b, {0, 0, 0, 255}, false, {0, 0, 800, 600}, sel);
        const PatternSampler sampler(quadrants(20), place);
        s.setDabColor([&](float x, float y) { return sampler.dabColor(x, y); });
        s.begin(points[0].first, points[0].second, 1);
        for (size_t i = 1; i < points.size(); ++i) s.lineTo(points[i].first, points[i].second, 1);
        return p;
    };
    const Plane disc = stamp({{600, 450}}, {}, 1, BlendMode::Normal, {});
    for (int x = 584; x <= 614; ++x) CHECK(disc.pixelAt(x, 440) == green);
    CHECK(disc.pixelAt(570, 450) == grey);
    CHECK(stamp({{511, 511}}, {}, 1, BlendMode::Normal, {}).pixelAt(511, 511) == white);
    CHECK(stamp({{510, 505}}, {}, 1, BlendMode::Normal, {}).pixelAt(510, 505) == red);
    CHECK(stamp({{505, 500}}, {}, 1, BlendMode::Normal, {}).pixelAt(505, 500) == blue);
    CHECK(stamp({{20, 10}}, {.scale = 2}, 1, BlendMode::Normal, {}).pixelAt(20, 10) == red);
    const Plane drag = stamp({{450, 150}, {750, 150}}, {}, 1, BlendMode::Normal, {});
    int reds = 0, greens = 0;
    for (int x = 455; x <= 705; ++x) {
        const Rgba8 c = drag.pixelAt(x, 150);
        CHECK(c.b == 0 && std::abs(c.r + c.g - 255) <= 3);
        reds += c == red;
        greens += c == green;
    }
    CHECK(reds > 60 && greens > 60);
    const Rgba8 half = stamp({{600, 450}}, {}, 0.5f, BlendMode::Normal, {}).pixelAt(600, 450);
    CHECK(std::abs(half.r - 64) <= 2 && std::abs(half.g - 191) <= 2);
    const Rgba8 product = stamp({{600, 450}}, {}, 1, BlendMode::Multiply, {}).pixelAt(600, 450);
    CHECK(product.r <= 2 && std::abs(product.g - 128) <= 2 && product.b <= 2);
    const Plane picked = stamp({{600, 450}}, {}, 1, BlendMode::Normal, Mask::rect(800, 600, {560, 400, 40, 100}));
    CHECK(picked.pixelAt(590, 450) == green && picked.pixelAt(610, 450) == grey);
}

static void testRetouchVisible()
{
    // « Échantillonner tous les calques » sur un calque vide : l'image floutée, accentuée ou étalée s'y dépose (PhotoCraft #207)
    const auto run = [](RetouchKind kind, bool all, const std::function<Rgba8(int, int)>& below, std::pair<int, int> span, float size, float strength) {
        Plane seen, layer;
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 100; ++x) seen.pixels.fillRect({x, y, 1, 1}, below(x, y));
        RetouchSettings r;
        r.kind = kind;
        r.strength = strength;
        r.protectDetail = false;
        BrushSettings b{.size = size, .hardness = 1, .spacing = 0.25f, .pressureSize = false};
        RetouchStroke s(layer, b, r, {0, 0, 100, 30});
        if (all) s.setVisible(seen);
        s.begin(static_cast<float>(span.first), 15, 1);
        s.lineTo(static_cast<float>(span.second), 15, 1);
        return layer;
    };
    const auto checker = [](int x, int y) { return (x + y) % 2 == 0 ? Rgba8{102, 102, 102, 255} : Rgba8{153, 153, 153, 255}; };
    for (const RetouchKind kind : {RetouchKind::Blur, RetouchKind::Sharpen}) {
        CHECK(run(kind, false, checker, {10, 40}, 16, 1).pixelAt(25, 15).a == 0);
        const Plane p = run(kind, true, checker, {10, 40}, 16, 1);
        const Rgba8 a = p.pixelAt(25, 15), c = p.pixelAt(26, 15);
        CHECK(a.a > 252 && p.pixelAt(80, 15).a == 0);
        CHECK(kind == RetouchKind::Blur ? std::abs(a.r - c.r) < 25 : std::abs(a.r - c.r) > 64);
    }
    const auto edge = [](int x, int) { return x < 30 ? Rgba8{255, 0, 0, 255} : Rgba8{255, 255, 255, 255}; };
    CHECK(run(RetouchKind::Smudge, false, edge, {20, 70}, 12, 0.8f).pixelAt(40, 15).a == 0);
    const Rgba8 dragged = run(RetouchKind::Smudge, true, edge, {20, 70}, 12, 0.8f).pixelAt(36, 15);
    CHECK(dragged.a > 252 && dragged.g < 153);
    // L'angle et l'arrondi de la forme valent aussi pour la retouche
    Plane grey;
    grey.pixels.fillRect({0, 0, 60, 60}, {100, 100, 100, 255});
    RetouchSettings dodge;
    dodge.kind = RetouchKind::Dodge;
    BrushSettings flat{.size = 40, .hardness = 1, .pressureSize = false, .angle = 90, .roundness = 0.2f};
    RetouchStroke(grey, flat, dodge, {0, 0, 60, 60}).begin(30, 30, 1);
    CHECK(grey.pixelAt(30, 14).r > 100 && grey.pixelAt(14, 30).r == 100);
}

static void testMixer()
{
    const Mask none;
    // Charge 0 : la forme sèche le long d'un long trait ; charge 100 % : elle ne sèche pas (mesures de PhotoCraft)
    for (const float load : {0.0f, 1.0f}) {
        Plane p;
        MixerState st;
        st.load({1, 0, 0, 1});
        MixerSettings m{.wet = 0, .load = load, .mix = 0, .flow = 1};
        MixerStroke stroke(p, nullptr, 8, 1, 0.25f, m, st, {0, 0, 800, 20}, none, false);
        stroke.begin(4, 10);
        stroke.lineTo(796, 10);
        const float start = p.pixelAt(10, 10).a / 255.0f, end = p.pixelAt(790, 10).a / 255.0f;
        CHECK(start > 0.95f);
        if (load == 0) {
            CHECK(end < start * 0.6f);
            CHECK(st.amount < 0.2f);
        } else {
            CHECK(end > 0.95f);
            CHECK(std::abs(st.amount - 1) < 1e-6f);
        }
    }
    CHECK(std::isinf(mixerSupplyLength(1)) && mixerSupplyLength(0.5f) > 390);
    // Humide : la forme ramasse le bleu et l'étale dans la moitié blanche
    {
        Plane p;
        p.pixels.fillRect({0, 0, 100, 20}, {0, 0, 255, 255});
        p.pixels.fillRect({100, 0, 100, 20}, {255, 255, 255, 255});
        MixerState st;
        st.load({1, 0, 0, 1});
        MixerSettings m{.wet = 1, .load = 0.3f, .mix = 0.9f, .flow = 1};
        MixerStroke stroke(p, nullptr, 8, 1, 0.25f, m, st, {0, 0, 200, 20}, none, false);
        stroke.begin(4, 10);
        stroke.lineTo(196, 10);
        const Rgba8 c = p.pixelAt(115, 10);
        CHECK(c.b > c.g + 12 && c.g < 242);
        CHECK(st.pickup && (*st.pickup)[2] > 0.2f);
    }
    // Trait humide (PhotoCraft #11942) : charge noire, Humidité 80, Charge 75, Mélange 90, forme floue de 35 px, de x 100 à
    // 380 sur une bande rouge puis verte ; le trait prend le rouge (Photoshop : 209, 29, 28 à x 105), la charge le teinte à
    // peine, il traîne le rouge dans le vert
    {
        Plane p;
        p.pixels.fillRect({0, 0, 200, 60}, {220, 30, 30, 255});
        p.pixels.fillRect({200, 0, 200, 60}, {30, 180, 60, 255});
        MixerState st;
        st.load({0, 0, 0, 1});
        MixerSettings m{.wet = 0.8f, .load = 0.75f, .mix = 0.9f, .flow = 1};
        MixerStroke stroke(p, nullptr, 35, 0, 0.25f, m, st, {0, 0, 400, 60}, none, false);
        stroke.begin(100, 30);
        stroke.lineTo(380, 30);
        const std::pair<int, std::array<int, 3>> photoshop[] = {{105, {209, 29, 28}}, {195, {206, 28, 27}}, {240, {150, 72, 37}}, {300, {85, 121, 47}}};
        for (const auto& [x, want] : photoshop) {
            const Rgba8 c = p.pixelAt(x, 30);
            CHECK(std::abs(c.r - want[0]) <= 12 && std::abs(c.g - want[1]) <= 12 && std::abs(c.b - want[2]) <= 12);
        }
    }
    // Fin de trait : « Nettoyer » vide la forme, « Charger » la remplit de la couleur de premier plan
    MixerState st;
    st.beginStroke({0, 1, 0, 1});
    CHECK(st.reservoir && st.amount == 1);
    st.amount = 0.3f;
    st.pickup = std::array<float, 4>{0, 0, 1, 1};
    st.endStroke({0, 1, 0, 1}, true, true);
    CHECK(!st.pickup && st.amount == 1 && (*st.reservoir)[1] == 1);
    st.endStroke({0, 1, 0, 1}, true, false);
    CHECK(!st.reservoir);
    // Alt + clic prend l'image sous la forme : gauche rouge, droite bleue ; elle se recharge à chaque trait (PhotoCraft
    // #11952), jusqu'à une autre couleur de premier plan. « Uniquement les couleurs unies » : le seul point cliqué
    const auto split = [](int x, int) { return x < 50 ? std::array<float, 4>{1, 0, 0, 1} : std::array<float, 4>{0, 0, 1, 1}; };
    const std::array<float, 4> green{0, 1, 0, 1};
    MixerState loaded;
    CHECK(loaded.sample(split, 50, 10, 16, 1, false, green, true) && loaded.tip.size() == 4096);
    CHECK(std::abs((*loaded.reservoir)[0] - 0.5f) < 0.05f);
    Plane dabbed;
    const MixerSettings dry{.wet = 0, .load = 1, .mix = 0, .flow = 1};
    MixerStroke(dabbed, nullptr, 16, 1, 0.25f, dry, loaded, {0, 0, 100, 20}, none, false).begin(30, 10);
    CHECK(dabbed.pixelAt(26, 10) == (Rgba8{255, 0, 0, 255}) && dabbed.pixelAt(34, 10) == (Rgba8{0, 0, 255, 255}));
    loaded.endStroke(green, true, true);
    CHECK(loaded.tip.size() == 4096 && loaded.amount == 1);
    loaded.beginStroke({0, 0, 0, 1});
    CHECK(loaded.tip.empty() && (*loaded.reservoir)[0] == 0);
    CHECK(loaded.sample(split, 50, 10, 16, 1, true, green, true) && loaded.tip.empty() && (*loaded.reservoir)[2] == 1 && (*loaded.reservoir)[0] == 0);
    loaded.endStroke(green, true, true);
    CHECK((*loaded.reservoir)[2] == 1);
    // Un endroit vide vide la forme, sauf si « Charger après chaque trait » est désactivé
    const auto empty = [](int, int) { return std::array<float, 4>{}; };
    CHECK(!loaded.sample(empty, 5, 5, 16, 1, false, green, false) && loaded.reservoir);
    CHECK(loaded.sample(empty, 5, 5, 16, 1, false, green, true) && !loaded.reservoir);
}

static void testRenderArt()
{
    // Un disque rouge rogné par le rectangle de découpe (test de PhotoCraft)
    Layer l;
    const std::vector<art::Prim> disc{[] {
        art::Prim p;
        p.capsule = false;
        p.a = {20, 20};
        p.ra = p.rb = 8;
        p.c0 = p.c1 = {1, 0, 0, 1};
        return p;
    }()};
    const Rect used = art::composite(l, disc, {0, 0, 20, 40}, nullptr);
    CHECK(used.right() == 20);
    CHECK(l.pixelAt(18, 20).r == 255 && l.pixelAt(18, 20).a == 255);
    CHECK(l.pixelAt(22, 20).a == 0); // hors de la découpe
    CHECK(l.pixelAt(2, 2).a == 0);
    // La sélection dose le dessin
    Layer m;
    const Mask half = Mask::rect(40, 40, {0, 0, 40, 40});
    CHECK(!art::composite(m, disc, {0, 0, 40, 40}, &half).empty());
    // Rendus déterministes, changés par la graine ; chaque arbre, cadre et flamme dessine quelque chose
    const Rect canvas{0, 0, 400, 300};
    CHECK(art::tree({}, canvas) == art::tree({}, canvas));
    art::TreeSpec seeded;
    seeded.seed = 7;
    CHECK(!(art::tree({}, canvas) == art::tree(seeded, canvas)));
    for (uint32_t k = 1; k <= art::kTreeTypes; ++k) {
        art::TreeSpec t;
        t.type = k;
        CHECK(!art::tree(t, canvas).empty());
    }
    for (uint32_t k = 1; k <= art::kFrameStyles; ++k) {
        art::FrameSpec f;
        f.frame = k;
        CHECK(!art::pictureFrame(f, canvas).empty());
    }
    const art::Polylines path{art::defaultFlamePath(canvas)};
    for (int t = 0; t < 6; ++t) {
        art::FlameSpec f;
        f.type = static_cast<art::FlameType>(t);
        CHECK(!art::flame(f, path).empty());
    }
    // Un arbre posé sur un calque : des pixels opaques près du pied
    Layer tl;
    CHECK(!art::composite(tl, art::tree({}, canvas), canvas, nullptr).empty());
    CHECK(tl.pixelAt(200, 280).a > 200);
}

static void testBakePath()
{
    const auto rect = [](double x, double y, double w, double h, PathOp op) {
        Subpath s;
        s.closed = true;
        s.op = op;
        s.knots = {Knot::corner(x, y), Knot::corner(x + w, y), Knot::corner(x + w, y + h), Knot::corner(x, y + h)};
        return s;
    };
    const auto area = [](const Path& p) {
        double sum = 0;
        for (float v : pathCoverage(p, {0, 0, 100, 100})) sum += v;
        return sum;
    };
    // 40 × 40 moins un carré de 20 × 20 qui déborde de moitié : 1600 − 200 = 1400 px (règle de PhotoCraft)
    Path p;
    p.subpaths = {rect(10, 10, 40, 40, PathOp::Combine), rect(40, 20, 20, 20, PathOp::Subtract)};
    CHECK(std::abs(area(p) - 1400) < 2);
    const Path baked = bakePath(p);
    CHECK(!baked.empty());
    for (const Subpath& sp : baked.subpaths) CHECK(sp.closed);
    CHECK(std::abs(area(baked) - 1400) < 4);
    CHECK(bakePath(Path{}).empty());
}

static void testProjectedLayer()
{
    // Carré 10 × 10 en (10, 10) envoyé sur un trapèze : haut resserré de 3 px de chaque côté
    Layer l;
    l.pixels.fillRect({10, 10, 10, 10}, {0, 0, 255, 255});
    const auto h = Homography::rectToQuad({10, 10, 20, 20}, Quad{{{13, 10}, {17, 10}, {20, 20}, {10, 20}}});
    CHECK(h.has_value());
    const Layer out = projectedLayer(l, *h, Resample::Bilinear);
    CHECK(out.pixelAt(15, 10).a > 200); // milieu du haut
    CHECK(out.pixelAt(11, 10).a == 0);  // coin haut coupé
    CHECK(out.pixelAt(11, 17).a > 200); // le bas reste large
    // L'identité ne change rien ; la sélection suit
    const auto id = Homography::rectToQuad({10, 10, 20, 20}, Quad{{{10, 10}, {20, 10}, {20, 20}, {10, 20}}});
    const Mask m = projectedMask(Mask::rect(40, 40, {10, 10, 10, 10}), *id, Resample::Bilinear, 40, 40);
    CHECK(m.bounds() == (Rect{10, 10, 10, 10}));
}

static void testWarp()
{
    const Box box{10, 20, 110, 70};
    // La grille identité rend chaque point de la boîte ; un fractionnement ne change pas la surface
    BezierMesh m = BezierMesh::identity(box, 1, 1);
    CHECK(m.points.size() == 16 && m.valid());
    const auto near = [](P2 a, P2 b) { return std::abs(a[0] - b[0]) < 1e-6 && std::abs(a[1] - b[1]) < 1e-6; };
    CHECK(near(m.eval(0.25, 0.5), P2{35, 45}));
    m.points[5] = {50, 10}; // une poignée intérieure
    const P2 before = m.eval(0.3, 0.4);
    CHECK(m.splitU(0.5) && m.splitV(0.25));
    CHECK(m.nx() == 7 && m.ny() == 7 && near(m.eval(0.3, 0.4), before));
    CHECK(!m.splitU(0.5)); // déjà une borne
    CHECK(m.removeSplitU(1) && m.removeSplitV(1) && m.us.size() == 2 && near(m.eval(0.3, 0.4), before));
    // Paramètre du point le plus proche
    const auto [s, t] = BezierMesh::identity(box, 1, 1).paramAt({60, 45});
    CHECK(std::abs(s - 0.5) < 1e-6 && std::abs(t - 0.5) < 1e-6);
    // Glisser un point d'ancrage emmène ses poignées ; tirer dans le carreau amène le point saisi sous le pointeur
    BezierMesh d = BezierMesh::identity(box, 2, 2);
    const auto base = d.points;
    d.dragPoint(base, 3 * d.nx() + 3, {5, -4}); // ancre du milieu
    CHECK(near(d.points[3 * d.nx() + 3], P2{65, 41}) && near(d.points[3 * d.nx() + 4], P2{base[3 * d.nx() + 4][0] + 5, base[3 * d.nx() + 4][1] - 4}));
    BezierMesh q = BezierMesh::identity(box, 1, 1);
    const auto qb = q.points;
    q.pull(qb, 0.4, 0.6, {7, 3});
    const P2 at = BezierMesh::identity(box, 1, 1).eval(0.4, 0.6);
    CHECK(near(q.eval(0.4, 0.6), P2{at[0] + 7, at[1] + 3}));
    CHECK(near(q.points[0], qb[0]) && near(q.points[15], qb[15])); // les coins ne bougent pas
    // Fractionnements de PhotoCraft : la grille par défaut se matérialise en tiers
    Warp w;
    w.bounds = box;
    w.mesh = BezierMesh::identity(box, 1, 1);
    CHECK(w.isIdentity());
    const auto cross = splitWarp(w, P2{60, 45}, WarpSplit::Crosswise);
    CHECK(cross && cross->mesh->us.size() == 5 && cross->mesh->vs.size() == 5);
    const auto horiz = splitWarp(w, P2{60, 45}, WarpSplit::Horizontal);
    CHECK(horiz && horiz->mesh->us.size() == 4 && horiz->mesh->vs.size() == 3);
    const auto back = splitWarp(*horiz, P2{60, 45}, WarpSplit::Remove);
    CHECK(back && back->mesh->us.size() == 2 && back->mesh->vs.size() == 2); // retour à la grille par défaut
    // Styles : Arc à +50 % garde les coins du bas sur la corde et soulève le milieu du haut
    Warp arc;
    arc.style = WarpStyle::Arc, arc.bend = 50, arc.bounds = box;
    CHECK(!arc.isIdentity());
    const auto [mx, my] = arc.map(60, 20);
    CHECK(std::abs(mx - 60) < 1e-6 && my < 20);
    const auto h = arc.bendHandle();
    CHECK(h && std::abs(arc.bendForHandle(*h) - 50) < 0.1);
    Warp none = arc;
    none.bend = 0;
    CHECK(none.isIdentity());
    // Le style en grille est le même carreau : mêmes points
    const BezierMesh am = arc.toMesh(2, 2);
    const auto [ax, ay] = arc.map(35, 55);
    const P2 ap = am.eval(0.25, 0.7);
    CHECK(std::abs(ax - ap[0]) < 1e-6 && std::abs(ay - ap[1]) < 1e-6);
    // Pixels : l'identité ne change rien ; un coin tiré emmène le carré
    Layer l;
    l.pixels.fillRect({10, 20, 100, 50}, {255, 0, 0, 255});
    const Layer same = warpedLayerMesh(l, w, Resample::Bilinear);
    CHECK(same.pixelAt(60, 45).a == 255 && same.pixelAt(11, 21).a == 255 && same.pixelAt(9, 45).a == 0 && same.pixelAt(111, 45).a == 0);
    Warp moved = w;
    for (P2& p : moved.mesh->points) p[0] += 30;
    const Layer shifted = warpedLayerMesh(l, moved, Resample::Bilinear);
    CHECK(shifted.pixelAt(130, 45).a == 255 && shifted.pixelAt(20, 45).a == 0);
    const Mask sm = warpedMask(Mask::rect(200, 100, {10, 20, 100, 50}), moved, Resample::Bilinear, 200, 100);
    CHECK(sm.bounds() == (Rect{40, 20, 100, 50}));
}

static void testScanCrop()
{
    // Cas de PhotoCraft : fond blanc cassé et trois rectangles texturés tournés
    const std::array<FoundPhoto, 3> truth{{{{150, 120}, 180, 120, 7, 0}, {{450, 130}, 160, 130, -12, 0}, {{300, 330}, 220, 110, 3, 0}}};
    const int w = 600, h = 440;
    std::vector<std::array<float, 4>> px(static_cast<size_t>(w * h), {0.97f, 0.97f, 0.96f, 1});
    for (size_t k = 0; k < truth.size(); ++k) {
        const FoundPhoto& p = truth[k];
        const double a = p.angle * std::numbers::pi / 180, sn = std::sin(a), cs = std::cos(a);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const double dx = x + 0.5 - p.center[0], dy = y + 0.5 - p.center[1];
                const double u = cs * dx + sn * dy, v = -sn * dx + cs * dy;
                if (std::abs(u) < p.width / 2 && std::abs(v) < p.height / 2) {
                    const auto t = static_cast<float>(std::sin(u * 0.05) * std::cos(v * 0.07));
                    px[static_cast<size_t>(y * w + x)] = {0.3f + 0.2f * t, 0.2f + 0.1f * static_cast<float>(k), 0.5f - 0.2f * t, 1};
                }
            }
    }
    const auto found = findPhotos(w, h, px);
    CHECK(found.size() == 3);
    for (size_t i = 0; i < std::min<size_t>(found.size(), 3); ++i) {
        CHECK(std::abs(found[i].angle - truth[i].angle) < 1);
        CHECK(std::abs(found[i].center[0] - truth[i].center[0]) < 3 && std::abs(found[i].center[1] - truth[i].center[1]) < 3);
        CHECK(std::abs(found[i].width - truth[i].width) < 6 && std::abs(found[i].height - truth[i].height) < 6);
    }
    CHECK(findPhotos(w, h, std::vector<std::array<float, 4>>(static_cast<size_t>(w * h), {1, 1, 1, 1})).empty());
    // Découpe : chaque photo redressée, opaque, à sa taille
    std::vector<uint8_t> merged(static_cast<size_t>(w * h) * 4);
    for (size_t i = 0; i < px.size(); ++i)
        for (size_t c = 0; c < 4; ++c) merged[i * 4 + c] = static_cast<uint8_t>(std::lround(px[i][c] * 255));
    const auto photos = cropAndStraighten(merged, w, h, nullptr);
    CHECK(photos.size() == 3 && std::abs(photos[0].width - 180) < 6 && std::abs(photos[0].height - 120) < 6);
    if (!photos.empty()) {
        const uint8_t* mid = photos[0].rgba.data() + (static_cast<size_t>(photos[0].height / 2) * static_cast<size_t>(photos[0].width) + static_cast<size_t>(photos[0].width / 2)) * 4;
        CHECK(mid[3] == 255 && mid[2] > mid[1]); // texture bleutée de la photo, pas le fond
    }
    // Avec une sélection autour de la seconde photo seulement
    const Mask sel = Mask::rect(w, h, {340, 20, 220, 220});
    CHECK(cropAndStraighten(merged, w, h, &sel).size() == 1);
    bool none = true;
    const Mask background = Mask::rect(w, h, {0, 400, 600, 40}); // une bande de fond seulement
    CHECK(cropAndStraighten(merged, w, h, &background, &none).empty() && !none);
}

static void testSeamCarve()
{
    // Un fond uni avec deux colonnes à fort contraste : rétrécir retire le fond et garde les colonnes intactes
    const int w = 40, h = 10;
    std::vector<float> img(static_cast<size_t>(w * h), 0.5f);
    for (int y = 0; y < h; ++y) img[static_cast<size_t>(y * w + 10)] = 0, img[static_cast<size_t>(y * w + 30)] = 1;
    const auto narrow = carveWidth(w, h, 1, img, {}, 30);
    CHECK(narrow.size() == static_cast<size_t>(30 * h));
    for (int y = 0; y < h; ++y) {
        int dark = 0, light = 0;
        for (int x = 0; x < 30; ++x) dark += narrow[static_cast<size_t>(y * 30 + x)] == 0, light += narrow[static_cast<size_t>(y * 30 + x)] == 1;
        CHECK(dark == 1 && light == 1);
    }
    // Agrandir double des coutures du fond : toujours une seule colonne de chaque
    const auto wide = carveWidth(w, h, 1, img, {}, 50);
    CHECK(wide.size() == static_cast<size_t>(50 * h));
    int dark = 0;
    for (int x = 0; x < 50; ++x) dark += wide[static_cast<size_t>(x)] == 0;
    CHECK(dark == 1);
    // Hauteur par transposition ; une couture suit l'énergie la plus faible
    const auto both = carve(w, h, 1, img, {}, 35, 6);
    CHECK(both.size() == static_cast<size_t>(35 * 6));
    const auto seam = carveWidth(3, 3, 1, std::vector<float>{0, 1, 1, 1, 0, 1, 1, 1, 0}, {}, 2);
    CHECK(seam.size() == 6);
    // Protection : une région protégée n'est pas touchée même si elle est uniforme
    std::vector<float> flat(static_cast<size_t>(w * h), 0.5f), prot(static_cast<size_t>(w * h), 0);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < 20; ++x) prot[static_cast<size_t>(y * w + x)] = 1, flat[static_cast<size_t>(y * w + x)] = 0.2f;
    const auto kept = carveWidth(w, h, 1, flat, prot, 25);
    int dim = 0;
    for (int x = 0; x < 25; ++x) dim += kept[static_cast<size_t>(x)] == 0.2f;
    CHECK(dim == 20);
    // Tons chair
    CHECK(skinMask(2, 1, 3, {0.8f, 0.55f, 0.45f, 0.2f, 0.5f, 0.8f}) == (std::vector<float>{1, 0}));
    // Sur un calque : taille demandée, prémultiplié ; Quantité 0 = mise à l'échelle simple
    Layer l;
    l.pixels.fillRect({0, 0, 40, 20}, {128, 128, 128, 255});
    l.pixels.fillRect({18, 0, 4, 20}, {255, 0, 0, 255});
    const auto out = contentAwareScaled(l, {0, 0, 40, 20}, 24, 20, {});
    CHECK(out.size() == static_cast<size_t>(24 * 20 * 4));
    int red = 0;
    for (int x = 0; x < 24; ++x) red += out[static_cast<size_t>(x) * 4] == 255 && out[static_cast<size_t>(x) * 4 + 1] == 0;
    CHECK(red == 4); // la bande rouge garde sa largeur
    ContentAwareOptions plain;
    plain.amount = 0;
    const auto scaled = contentAwareScaled(l, {0, 0, 40, 20}, 24, 20, plain);
    red = 0;
    for (int x = 0; x < 24; ++x) red += scaled[static_cast<size_t>(x) * 4] > 200 && scaled[static_cast<size_t>(x) * 4 + 1] < 60;
    CHECK(red < 4);
}

static void testShapesInFrench()
{
    // Les formes s'écrivent et se relisent de même quand la langue du programme met une virgule décimale
    // (l'interface appelle setlocale avec la langue du système)
    const std::vector<ShapeGroup> plain = builtinShapes();
    const auto parsed = parseShape("M 1.5 2.25 L 3 4 L 0.5 4 Z");
    CHECK(parsed && parsed->subpaths.size() == 1 && parsed->subpaths[0].knots[0].anchor.x == 1.5);
    if (std::setlocale(LC_ALL, "fr_FR.UTF-8")) {
        const std::vector<ShapeGroup> french = builtinShapes();
        CHECK(french.size() == plain.size());
        for (size_t g = 0; g < std::min(french.size(), plain.size()); ++g) {
            CHECK(french[g].items.size() == plain[g].items.size());
            for (size_t i = 0; i < std::min(french[g].items.size(), plain[g].items.size()); ++i)
                CHECK(french[g].items[i].path == plain[g].items[i].path);
        }
        const auto again = parseShape("M 1.5 2.25 L 3 4 L 0.5 4 Z");
        CHECK(again && *again == *parsed);
        CHECK(parseShape(shapeToText(*parsed)) == parsed);
        std::setlocale(LC_ALL, "C");
    }
}

static void testLayerCss()
{
    // Formats de Photoshop (mesurés par PhotoCraft)
    CHECK(cssNumber(0.5) == "0.5" && cssNumber(12.0004) == "12" && cssNumber(1.23456) == "1.235");
    CHECK(cssPosition(49.8125) == "49.812" && cssPosition(176.5668) == "176.566" && cssPosition(127.1) == "127.1");
    // Un point décimal même quand la langue du programme met une virgule (l'interface est en français)
    if (const char* fr = std::setlocale(LC_NUMERIC, "fr_FR.UTF-8")) {
        (void)fr;
        CHECK(cssNumber(0.5) == "0.5" && cssPosition(5) == "5");
        std::setlocale(LC_NUMERIC, "C");
    }
    CHECK(cssClassName("Calque 1") == "Calque_1" && cssClassName("3-d") == "_3_d" && cssClassName("") == "layer");
    CHECK(cssQuoted("a\"b") == "\"a\\\"b\"");
    // Arrière-plan, un groupe contenant un calque de pixels : rangs 1, (fin du groupe 2), 3, groupe 4
    Document d(200, 100);
    d.addLayer("Arrière-plan");
    d.layer(0).pixels.fillRect({0, 0, 200, 100}, {255, 255, 255, 255});
    const int pix = d.addLayer("Logo 2");
    d.layer(pix).pixels.fillRect({10, 20, 30, 40}, {255, 0, 0, 255});
    d.layer(pix).opacity = 128;
    const int g = d.groupLayers(pix, pix, "Groupe 1");
    CHECK(g >= 0);
    // Le calque seul : son image, son opacité, sa place
    d.setActive(d.childrenOf(g)[0]);
    CHECK(canCopyCss(d));
    std::string css = layerCss(d, "Arial");
    CHECK(css == ".Logo_2 {\n  background-image: url(\"Logo 2.png\");\n  opacity: 0.502;\n  position: absolute;\n  left: 10px;\n"
                 "  top: 20px;\n  width: 30px;\n  height: 40px;\n  z-index: 3;\n}\n");
    // Le groupe : sa boîte puis son contenu, sans ligne vide entre les deux
    d.setActive(g);
    css = layerCss(d, "Arial");
    CHECK(css.rfind(".Groupe_1 {\n  position: absolute;\n  left: 10px;\n  top: 20px;\n  width: 30px;\n  height: 40px;\n  z-index: 4;\n}\n.Logo_2 {", 0) == 0);
    // Deux calques choisis : pas de CSS
    d.setLayerSelected(0, true);
    CHECK(!canCopyCss(d) && layerCss(d, "Arial").empty());
}

static void testDuplicateAndGroup()
{
    // Noms des copies : le premier libre, la racine sans « copie N »
    Document d(40, 30);
    const auto add = [&](const char* name, int depth = 0) {
        Layer l;
        l.name = name;
        l.depth = depth;
        return l;
    };
    const auto names = [](const Document& doc) {
        std::string s;
        for (const Layer& l : doc.layers()) s += std::string(static_cast<size_t>(l.depth), '-') + l.name + (l.group ? "/ " : " ");
        return s;
    };
    d.restore({add("a"), add("b"), add("c")}, 1);
    CHECK(d.copyName("a", "copie") == "a copie" && d.copyName("a copie 7", "copie") == "a copie" && d.copyName("a copie x", "copie") == "a copie x copie");
    CHECK(d.duplicateSelected("copie") && names(d) == "a b b copie c " && d.active() == 2);
    CHECK(d.duplicateSelected("copie") && d.layer(3).name == "b copie 2");
    // Plusieurs calques : un bloc au-dessus du plus haut ; deux copies d'un même lien ont un lien à elles
    d.restore({add("a"), add("b"), add("c"), add("d")}, 0);
    for (int i : {0, 2}) d.layer(i).link = 5;
    d.layer(3).link = 7;
    for (int i : {0, 2}) d.layer(i).selected = true;
    CHECK(d.duplicateSelected("copie") && names(d) == "a b c a copie c copie d ");
    CHECK(d.layer(0).link == 5 && d.layer(3).link == d.layer(4).link && d.layer(3).link > 7);
    CHECK(d.isSelected(3) && d.isSelected(4) && !d.isSelected(0));
    // Groupe d'après des calques : le calque écrêté suit sa base, et tous deux gardent les verrous du groupe quitté
    const auto locked = [&] {
        Layer source = add("Source"), target = add("Cible"), clip = add("Ecrete", 1);
        source.group = target.group = clip.clipped = true;
        source.locks = LockAll;
        Document g(16, 16);
        g.restore({add("Base", 1), clip, source, add("Reste", 1), target}, 0);
        g.layer(0).selected = g.layer(3).selected = true;
        g.refreshGroupLocks();
        return g;
    };
    Document g = locked();
    CHECK(g.layer(0).pixelsLocked() && g.layer(0).locks == 0 && !g.layer(3).pixelsLocked());
    CHECK(g.groupSelected("G", true) >= 0 && names(g) == "Source/ --Base --Ecrete --Reste -G/ Cible/ ");
    CHECK(g.layer(1).locks == LockAll && g.layer(2).locks == LockAll && g.layer(2).clipped && g.layer(3).locks == 0);
    g = locked();
    CHECK(g.groupSelected("G") >= 0 && g.layer(1).locks == 0); // Associer les calques : verrous inchangés
    // Un calque écrêté groupé sans sa base est libéré
    Layer clip = add("e");
    clip.clipped = true;
    d.restore({add("a"), clip, add("b")}, 1);
    CHECK(d.groupSelected("G") >= 0 && !d.layer(1).clipped);
}

static void testToolbarPreset()
{
    const auto tool = [](const char* key, std::optional<std::string> letter) {
        ToolbarPreset::Tool t;
        std::copy_n(key, 4, t.key.begin());
        t.letter = std::move(letter);
        return t;
    };
    ToolbarPreset p;
    p.toolbar = {{tool("arwT", "V"), tool("ArtT", "V")}, {tool("blur", std::nullopt)}};
    p.extras = {{tool("zoom", "")}};
    std::vector<uint8_t> bytes = encodeToolbarPreset(p);
    // En-tête relevé par PhotoCraft : un nom réduit à un zéro, la classe null, onze clés
    const std::vector<uint8_t> head{0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 'n', 'u', 'l', 'l', 0, 0, 0, 11, 0, 0, 0, 0, 't', 'v', 'e', 'r'};
    CHECK(std::equal(head.begin(), head.end(), bytes.begin()));
    ToolbarPreset back;
    CHECK(decodeToolbarPreset(bytes.data(), bytes.size(), back) && back == p);
    CHECK(!decodeToolbarPreset(bytes.data(), bytes.size() - 1, back) && back == p);
    bytes.push_back(0);
    CHECK(!decodeToolbarPreset(bytes.data(), bytes.size(), back));
}

static void testLayerSvg()
{
    // Valeurs de PhotoCraft (layer_copy_svg_tests.rs) : 60 s'écrit « 60.000 », 70 % vaut 179 / 255
    CHECK(svgNumber(60) == "60.000" && svgNumber(-0.0001) == "0.000" && svgNumber(1.23456) == "1.235");
    CHECK(svgOpacity(0.5) == "0.502" && svgOpacity(0.7) == "0.702" && svgOpacity(0.4) == "0.400" && svgOpacity(1) == "1.000");
    const std::string head = "<svg xmlns=\"http://www.w3.org/2000/svg\" xmlns:xlink=\"http://www.w3.org/1999/xlink\" ";
    const auto shape = [](Document& d, std::vector<PathPoint> pts, std::array<float, 3> color) {
        const int i = d.addLayer("Forme");
        Layer& l = d.layer(i);
        FillContent f;
        f.color = color;
        l.fill = std::make_shared<const FillContent>(f);
        l.shape = true;
        l.vmask.emplace();
        Subpath s;
        s.closed = true;
        for (PathPoint p : pts) s.knots.push_back(Knot::corner(p.x, p.y));
        l.vmask->path.subpaths = {s};
        return i;
    };
    Document d(400, 300);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({100, 80, 200, 140}, {50, 100, 200, 255});
    d.setActive(0);
    CHECK(layerSvg(d, "Arial") == head + "width=\"200px\" height=\"140px\">\n<image x=\"0px\" y=\"0px\" width=\"200px\" height=\"140px\" "
                                         "xlink:href=\"data:image/png;base64,\"/>\n</svg>");
    // Un rectangle tracé à l'envers depuis un autre coin : depuis son coin haut gauche, dans le sens horaire
    const int r = shape(d, {{70, 60}, {70, 20}, {10, 20}, {10, 60}}, {1, 0, 0});
    const std::string plain = head + "width=\"60px\" height=\"40px\">\n<path fill-rule=\"evenodd\" fill=\"rgb(255, 0, 0)\"\n"
                                     "d=\"M0.000,0.000 L60.000,0.000 L60.000,40.000 L0.000,40.000 L0.000,0.000 Z\"/>\n</svg>";
    CHECK(layerSvg(d, "Arial") == plain);
    // Contour centré de 4 px, fond à 70 %, opacité à 50 % : l'ordre mesuré, et 2 px de plus de chaque côté
    d.layer(r).stroke = ShapeStroke{};
    d.layer(r).stroke->width = 4;
    d.layer(r).stroke->color = {0, 0, 1};
    d.layer(r).stroke->align = StrokeAlign::Center;
    d.layer(r).stroke->cap = LineCap::Round;
    d.layer(r).stroke->join = LineJoin::Bevel;
    d.layer(r).opacity = 128;
    d.layer(r).fillOpacity = 179;
    std::string svg = layerSvg(d, "Arial");
    CHECK(svg.find("width=\"64px\" height=\"44px\"") != std::string::npos);
    CHECK(svg.find("<path fill-rule=\"evenodd\" stroke=\"rgb(0, 0, 255)\" stroke-width=\"4px\" stroke-linecap=\"round\" stroke-linejoin=\"bevel\" "
                   "fill-opacity=\"0.702\" opacity=\"0.502\" fill=\"rgb(255, 0, 0)\"\n") != std::string::npos);
    d.layer(r).stroke.reset();
    d.layer(r).opacity = d.layer(r).fillOpacity = 255;
    // Ombre portée : un filtre, l'élément dans un <g> ; lumière à 120°, l'ombre tombe en bas à droite
    LayerStyle style;
    Effect shadow = defaultEffect(FxKind::DropShadow);
    shadow.distance = 10;
    shadow.size = 4;
    style.items = {shadow};
    d.layer(r).style = std::make_shared<const LayerStyle>(style);
    svg = layerSvg(d, "Arial");
    CHECK(svg.find("<feOffset in=\"SourceAlpha\" dx=\"5.000\" dy=\"9.000\"") != std::string::npos);
    CHECK(svg.find("stdDeviation=\"1.581\"") != std::string::npos && svg.find("<g filter=\"url(#Filter_0)\">\n<path ") != std::string::npos);
    d.layer(r).style.reset();
    // Un groupe : ses enfants visibles, du bas vers le haut, sans enveloppe
    const int blue = shape(d, {{100, 20}, {130, 20}, {130, 50}, {100, 50}}, {0, 0, 1});
    const int g = d.groupLayers(r, blue, "Groupe");
    d.setActive(g);
    svg = layerSvg(d, "Arial");
    CHECK(svg.find("width=\"120px\" height=\"40px\"") != std::string::npos && svg.find("<g") == std::string::npos);
    CHECK(svg.find("rgb(255, 0, 0)") < svg.find("rgb(0, 0, 255)") && svg.find("M90.000,0.000") != std::string::npos);
}

static void testPngText()
{
    // Un PNG minimal (1 × 1) : le bloc iTXt ajouté se relit, la clé peut contenir un deux-points
    const uint8_t png[] = {0x89, 'P', 'N', 'G', 0x0d, 0x0a, 0x1a, 0x0a, 0, 0, 0, 13, 'I', 'H', 'D', 'R', 0, 0, 0, 1, 0, 0, 0, 1, 8, 2, 0, 0, 0,
                           0x90, 0x77, 0x53, 0xde, 0, 0, 0, 0, 'I', 'E', 'N', 'D', 0xae, 0x42, 0x60, 0x82};
    const std::vector<uint8_t> bytes(png, png + sizeof png);
    const std::string xmp = "<x:xmpmeta>Élise © 2026</x:xmpmeta>";
    const auto out = pngWithText(bytes, "XML:com.adobe.xmp", xmp);
    CHECK(out.size() == bytes.size() + 12 + 17 + 5 + xmp.size()); // longueur, type et CRC ; clé ; 5 octets de champs
    CHECK(std::memcmp(out.data() + 33 + 4, "iTXt", 4) == 0);
    CHECK(pngText(out, "XML:com.adobe.xmp") == xmp);
    CHECK(!pngText(out, "XML"));
    CHECK(!pngText(bytes, "XML:com.adobe.xmp"));
    CHECK(pngWithText({1, 2, 3}, "a", "b").empty());
}

static void testFileInfo()
{
    // Les informations sur le fichier font l'aller-retour dans le format natif ; l'annulation n'y touche pas
    Document d(10, 10);
    d.addLayer("Calque 1");
    d.info.title = "Titre";
    d.info.author = "Moi";
    d.info.description = "Une description\nsur deux lignes";
    d.info.keywords = "un; deux";
    d.info.copyrightStatus = 1;
    d.info.copyright = "© 2026";
    d.info.copyrightUrl = "https://exemple.fr";
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document back;
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.info == d.info);
    History h;
    h.reset(d, "Ouvrir");
    h.push(d, "Pinceau");
    d.info.title = "Autre";
    CHECK(h.undo(d) && d.info.title == "Autre");
    // Sans informations, pas de bloc INFO
    Document plain(10, 10);
    plain.addLayer("Calque 1");
    const std::vector<uint8_t> plainBytes = encodeDocument(plain);
    CHECK(std::search(plainBytes.begin(), plainBytes.end(), "INFO", "INFO" + 4) == plainBytes.end());
}

static void testPrintLayout()
{
    // 720 × 360 px à 72 ppp sur une feuille Letter (612 × 792 pt) : 10 × 5 pouces, centré
    PrintSettings s;
    auto l = printLayout(720, 360, 72, 612, 792, s);
    CHECK(l && std::abs(l->image.w - 720) < 1e-9 && std::abs(l->image.x - (612 - 720) / 2.0) < 1e-9);
    // 300 ppp : la même image fait 2,4 × 1,2 pouces
    l = printLayout(720, 360, 300, 612, 792, s);
    CHECK(l && std::abs(l->image.w - 172.8) < 1e-9 && std::abs(l->image.h - 86.4) < 1e-9);
    // Mise à l'échelle du support : la feuille moins 18 pt (36 pt avec des repères)
    s.scaleToFit = true;
    l = printLayout(720, 360, 72, 612, 792, s);
    CHECK(l && std::abs(l->image.w - 576) < 1e-9 && std::abs(l->image.x - 18) < 1e-9);
    s.marks.cornerCrop = true;
    l = printLayout(720, 360, 72, 612, 792, s);
    CHECK(l && std::abs(l->image.w - 540) < 1e-9 && std::abs(l->image.x - 36) < 1e-9);
    // Position manuelle en pouces depuis le coin haut gauche, échelle 50 %
    s = {};
    s.center = false, s.top = 1, s.left = 0.5, s.scale = 50;
    l = printLayout(720, 360, 72, 612, 792, s);
    CHECK(l && l->image.x == 36 && l->image.y == 72 && l->image.w == 360 && l->scale == 0.5);
    // Repères de coupe aux angles : 8 traits hors de l'image ; avec 9 pt de fond perdu, sur la ligne de coupe
    PrintMarks m;
    m.cornerCrop = true;
    const PrintRect r{100, 100, 200, 100};
    auto seg = printMarkSegments(m, r);
    CHECK(seg.size() == 8 && seg[0].x0 == 94 && seg[0].x1 == 76 && seg[0].y0 == 100);
    m.bleed = 9;
    seg = printMarkSegments(m, r);
    CHECK(seg[0].y0 == 109 && seg[1].x0 == 109 && seg[1].y0 == 94);
    // Fond perdu plus large que la moitié de l'image : impossible
    s = {};
    s.marks.cornerCrop = true, s.marks.bleed = 400;
    CHECK(!printLayout(720, 360, 72, 612, 792, s));
    // Repères au centre (4 traits) et de montage (4 cercles avec leur croix)
    m = {};
    m.centerCrop = m.registration = true;
    CHECK(printMarkSegments(m, r).size() == 12 && registrationCenters(m, r).size() == 4);
    CHECK(registrationCenters(m, r)[0][1] == 100 - 15);
}

static void testGif()
{
    // Aller-retour : petite palette, puis 256 couleurs au hasard (la table LZW se remplit et repart)
    for (const auto& [w, h, colors] : {std::tuple{7, 5, 3}, std::tuple{300, 300, 256}, std::tuple{1, 1, 1}}) {
        std::vector<Rgba8> palette;
        for (int i = 0; i < colors; ++i) palette.push_back({static_cast<uint8_t>(i), static_cast<uint8_t>(255 - i), static_cast<uint8_t>(i * 7), 255});
        std::vector<uint8_t> idx(static_cast<size_t>(w * h));
        uint32_t seed = 12345;
        for (auto& v : idx) {
            seed = seed * 1103515245 + 12345;
            v = static_cast<uint8_t>((seed >> 16) % static_cast<uint32_t>(colors));
        }
        const auto data = encodeGif(w, h, idx, palette, colors > 2 ? 2 : -1);
        int rw = 0, rh = 0, tr = -2;
        std::vector<uint8_t> back;
        std::vector<Rgba8> pal;
        CHECK(decodeGif(data, rw, rh, back, pal, tr));
        CHECK(rw == w && rh == h && tr == (colors > 2 ? 2 : -1));
        CHECK(std::equal(idx.begin(), idx.end(), back.begin()));
        CHECK(pal.size() >= palette.size() && pal[0].g == 255);
    }
}

// Taille de l'image, filtres mesurés de Photoshop : moitié en Bicubique d'un calque entouré de vide (valeurs de PhotoCraft,
// image_size_layer_edge_tests, à deux niveaux près)
static void testResizeFilters()
{
    Document d(400, 300);
    d.addLayer("Arrière-plan");
    d.layer(0).background = true;
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.layer(0).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
    d.layer(0).pixels.fillRect({300, 200, 100, 100}, {0, 0, 255, 255});
    d.addLayer("Top");
    d.layer(1).pixels.fillRect({175, 125, 50, 50}, {0, 255, 0, 255});
    resizeDocument(d, 200, 150, Resample::Bicubic);
    CHECK((contentBounds(d.layer(1)) == Rect{87, 62, 26, 26}));
    const struct {
        int x, y;
        Rgba8 c;
    } wanted[] = {{87, 75, {64, 255, 64, 255}},    {88, 75, {0, 255, 0, 255}},     {111, 75, {0, 255, 0, 255}},    {112, 75, {64, 255, 64, 255}},
                  {113, 75, {255, 255, 255, 255}}, {100, 62, {64, 255, 64, 255}},  {100, 86, {0, 255, 0, 255}},    {100, 87, {64, 255, 64, 255}},
                  {100, 88, {255, 255, 255, 255}}, {87, 62, {112, 255, 112, 255}}, {112, 87, {112, 255, 112, 255}}, {49, 10, {255, 15, 15, 255}},
                  {50, 10, {255, 240, 240, 255}}};
    for (const auto& w : wanted) {
        const Rgba8 p = compositeAt(d, w.x, w.y);
        CHECK(std::abs(p.r - w.c.r) <= 2 && std::abs(p.g - w.c.g) <= 2 && std::abs(p.b - w.c.b) <= 2);
    }
    // Conserver les détails à 200 % : une arête raide, sans halo (valeurs mesurées par PhotoCraft, #14794) ; réduire : plus net
    {
        Document big(400, 300);
        big.addLayer("Fond");
        big.layer(0).pixels.fillRect(big.bounds(), {255, 255, 255, 255});
        big.layer(0).pixels.fillRect({0, 0, 100, 100}, {255, 0, 0, 255});
        Document half = big, sharper = big, automatic = big;
        resizeDocument(big, 800, 600, Resample::PreserveDetails);
        resizeDocument(automatic, 800, 600, Resample::Automatic);
        const int edge[] = {0, 0, 0, 8, 247, 255, 255, 255, 255};
        for (int k = 0; k < 9; ++k) CHECK(std::abs(big.layer(0).pixelAt(196 + k, 20).g - edge[k]) <= 2);
        CHECK(automatic.layer(0).pixelAt(199, 20) == big.layer(0).pixelAt(199, 20));
        resizeDocument(half, 200, 150, Resample::PreserveDetails);
        resizeDocument(sharper, 200, 150, Resample::BicubicSharper);
        for (int x = 46; x < 54; ++x) CHECK(half.layer(0).pixelAt(x, 10) == sharper.layer(0).pixelAt(x, 10));
    }
    // Un axe qui touche la zone de travail répète son bord, l'autre garde sa couverture
    Document wide(400, 300);
    wide.addLayer("Top");
    wide.layer(0).pixels.fillRect({1, 1, 398, 298}, {0, 255, 0, 255});
    resizeDocument(wide, 200, 150, Resample::Bicubic);
    CHECK(std::abs(wide.layer(0).pixelAt(100, 0).a - 191) <= 2 && wide.layer(0).pixelAt(100, 1).a >= 253);
    // Sous la moitié, le bilinéaire est la moyenne des pixels couverts ; les autres filtres gardent un aplat
    Document e(40, 40);
    e.addLayer("Fond");
    for (int x = 0; x < 40; ++x) e.layer(0).pixels.fillRect({x, 0, 1, 40}, x % 4 ? Rgba8{0, 0, 0, 255} : Rgba8{200, 200, 200, 255});
    const Document f = e;
    resizeDocument(e, 10, 10, Resample::Bilinear);
    CHECK(e.layer(0).pixelAt(4, 4).r == 50);
    for (const Resample r : {Resample::Bicubic, Resample::BicubicSmoother, Resample::BicubicSharper, Resample::BicubicAutomatic, Resample::PreserveDetails})
        for (const int size : {3, 17, 90}) {
            Document g = f;
            const int h = size == 17 ? 80 : size;
            g.layer(0).pixels.fillRect({0, 0, 40, 40}, {90, 120, 200, 255});
            resizeDocument(g, size, h, r);
            CHECK((compositeAt(g, 0, 0) == Rgba8{90, 120, 200, 255}) && (compositeAt(g, size - 1, h - 1) == Rgba8{90, 120, 200, 255}));
        }
}

// Taille de la zone de travail : réduire coupe l'arrière-plan, pas les autres calques (valeurs de PhotoCraft, #14538)
static void testResizeCanvas()
{
    Document d(400, 300);
    d.addLayer("Arrière-plan");
    d.layer(0).background = true;
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.layer(0).pixels.fillRect({300, 200, 100, 100}, {0, 0, 255, 255});
    d.addLayer("Edge");
    d.layer(1).pixels.fillRect({350, 125, 50, 50}, {0, 255, 0, 255});
    resizeCanvas(d, {0, 0, 350, 300});
    resizeCanvas(d, {0, 0, 400, 300});
    CHECK((d.layer(0).pixelAt(325, 250) == Rgba8{0, 0, 255, 255}));
    CHECK(d.layer(0).pixelAt(375, 250).a == 0);
    CHECK((d.layer(1).pixelAt(375, 150) == Rgba8{0, 255, 0, 255}));
}

// Effacer : min(alpha, sélection) retiré, un pixel opaque garde 1 − sélection
static void testLiftPixels()
{
    Plane p;
    p.pixels.fillRect({0, 0, 1, 1}, {100, 100, 100, 100});
    p.pixels.fillRect({1, 0, 1, 1}, {200, 100, 50, 255});
    const uint8_t cover[2] = {100, 100};
    clearPixels(p, {0, 0, 2, 1}, Mask::fromBytes(2, 1, cover, 2), true);
    CHECK(p.pixelAt(0, 0).a == 0);
    CHECK(p.pixelAt(1, 0).a == 155 && p.pixelAt(1, 0).r == 122);
}

static void testPerspectiveCrop()
{
    // Tailles mesurées sur Photoshop (PhotoCraft, perspective_crop_size_tests.rs), document 800 × 500
    const std::array<double, 2> center{400, 250};
    const auto near = [](std::pair<double, double> s, int w, int h) { return std::abs(std::lround(s.first) - w) <= 1 && std::abs(std::lround(s.second) - h) <= 1; };
    const Quad skewed{{{100, 50}, {700, 80}, {760, 450}, {40, 420}}};
    const Quad past{{{100, 50}, {872, 50}, {872, 550}, {100, 450}}};
    const Quad rectangle{{{100, 50}, {700, 50}, {700, 450}, {100, 450}}};
    CHECK(near(quadFreeSize(skewed, center), 731, 588));
    CHECK(near(quadFreeSize(past, center), 778, 500));
    CHECK(quadFreeSize(rectangle, center) == std::pair(600.0, 400.0));
    // Un quadrilatère à peine fuyant : la taille vient de la perspective, pas des côtés, et garde le détail des deux axes
    for (const auto& [x, width, height] : {std::tuple{697.0, 1002.6, 402.4}, {698.0, 1124.9, 401.6}}) {
        const auto [w, h] = quadFreeSize({{{100, 50}, {700, 50}, {x, 384}, {100, 450}}}, center);
        CHECK(std::abs(w - width) <= 1 && std::abs(h - height) <= 1);
    }
    // À un ou deux pixels d'un rectangle, la taille reste celle des côtés
    for (const double e : {0.25, 0.5, 1.0, 2.0})
        for (const double ty : {0.0, e}) {
            const auto [w, h] = quadFreeSize({{{100, 50}, {700 + e, 50 + ty}, {700, 450 + e}, {100 - e, 450}}}, center);
            CHECK(std::abs(w - 600) <= 2 * e + 1 && std::abs(h - 400) <= 2 * e + 1);
        }
    // Une feuille de 600 × 400 photographiée retrouve ses proportions, même de presque en face
    for (const double focal : {600.0, 1000.0, 1600.0})
        for (const auto& [yaw, pitch] : {std::pair{20.0, 15.0}, {30.0, 10.0}, {-25.0, 20.0}, {15.0, -30.0}, {3.0, 2.0}, {1.0, 1.0}}) {
            const double a = yaw * std::numbers::pi / 180, b = pitch * std::numbers::pi / 180;
            Quad q;
            const double xs[4] = {-300, 300, 300, -300}, ys[4] = {-200, -200, 200, 200};
            for (size_t i = 0; i < 4; ++i) {
                const double k = focal / (-std::sin(a) * std::cos(b) * xs[i] + std::sin(b) * ys[i] + focal * 1.2);
                q[i] = {400 + std::cos(a) * xs[i] * k, 250 + (std::sin(a) * std::sin(b) * xs[i] + std::cos(b) * ys[i]) * k};
            }
            const auto [w, h] = quadFreeSize(q, center);
            CHECK(std::abs(w / h - 1.5) < 1e-3);
        }
    for (const auto& [q, width, height] : {std::tuple{Quad{{{250, 150}, {550, 165}, {580, 350}, {220, 335}}}, 366.0, 294.0},
                                           {Quad{{{100, 150}, {750, 50}, {700, 450}, {50, 350}}}, 1446.0, 432.0}}) {
        const auto [w, h] = quadFreeSize(q, center);
        CHECK(std::abs(w / width - 1) < 0.05 && std::abs(h / height - 1) < 0.05);
    }
    CHECK(convexQuad(skewed) && !convexQuad({{{0, 0}, {10, 10}, {10, 0}, {0, 10}}}) && convexQuadAnyWinding({{{0, 0}, {0, 10}, {10, 10}, {10, 0}}}));
    // Un rectangle droit : c'est un recadrage
    {
        Document d(100, 80);
        d.addLayer("Calque 1");
        Layer& l = d.layer(0);
        l.pixels.fillRect({0, 0, 100, 80}, {255, 255, 255, 255});
        l.pixels.fillRect({30, 20, 10, 10}, {255, 0, 0, 255});
        CHECK(perspectiveCrop(d, {{{20, 10}, {80, 10}, {80, 70}, {20, 70}}}, 60, 60));
        CHECK(d.width() == 60 && d.height() == 60);
        CHECK(d.layer(0).pixels.pixel(15, 15) == (Rgba8{255, 0, 0, 255}));
        CHECK(d.layer(0).pixels.pixel(25, 25) == (Rgba8{255, 255, 255, 255}));
        CHECK(d.layer(0).pixels.pixel(60, 10).a == 0); // hors du document : supprimé
    }
    // Un trapèze redressé : ses quatre coins vont aux coins du rectangle, et la sélection suit
    {
        Document d(200, 200);
        d.addLayer("Calque 1");
        Layer& l = d.layer(0);
        l.pixels.fillRect({0, 0, 100, 200}, {255, 0, 0, 255});
        l.pixels.fillRect({100, 0, 100, 200}, {0, 0, 255, 255});
        d.setSelection(Mask::rect(200, 200, {0, 0, 100, 200}));
        const Quad trap{{{60, 20}, {140, 20}, {190, 180}, {10, 180}}};
        CHECK(perspectiveCrop(d, trap, 100, 100, Resample::Nearest));
        CHECK(d.layer(0).pixels.pixel(10, 50) == (Rgba8{255, 0, 0, 255}) && d.layer(0).pixels.pixel(90, 50) == (Rgba8{0, 0, 255, 255}));
        CHECK(d.selection().at(10, 50) == 255 && d.selection().at(90, 50) == 0);
        // Le milieu du bord haut (100, 20) reste au milieu
        CHECK(d.layer(0).pixels.pixel(48, 0).r == 255 && d.layer(0).pixels.pixel(52, 0).b == 255);
    }
    // Quadrilatère croisé : refusé, rien ne change
    Document d(50, 50);
    CHECK(!perspectiveCrop(d, {{{0, 0}, {40, 40}, {40, 0}, {0, 40}}}, 10, 10) && d.width() == 50);
}

static Subpath rectPath(double x0, double y0, double x1, double y1, PathOp op = PathOp::Combine)
{
    Subpath s;
    s.closed = true;
    s.op = op;
    for (const auto [x, y] : {std::pair{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}) s.knots.push_back(Knot::corner(x, y));
    return s;
}

static void testPaths()
{
    // Rectangle aligné sur les pixels : couverture pleine dedans, nulle dehors ; un bord au demi-pixel donne 0,5
    {
        Path p;
        p.subpaths.push_back(rectPath(2, 2, 6, 5.5));
        const std::vector<float> c = pathCoverage(p, {0, 0, 8, 8});
        CHECK(std::abs(c[3 * 8 + 3] - 1) < 1e-4f && c[0] == 0 && std::abs(c[5 * 8 + 3] - 0.5f) < 1e-4f);
        // Opérations : Soustraire, Intersection, Exclure ; le premier sous-tracé combine toujours
        Path sub = p;
        sub.subpaths.push_back(rectPath(4, 0, 8, 8, PathOp::Subtract));
        const std::vector<float> s = pathCoverage(sub, {0, 0, 8, 8});
        CHECK(s[3 * 8 + 3] > 0.99f && s[3 * 8 + 5] == 0);
        Path in = p;
        in.subpaths.push_back(rectPath(4, 0, 8, 8, PathOp::Intersect));
        const std::vector<float> i = pathCoverage(in, {0, 0, 8, 8});
        CHECK(i[3 * 8 + 3] == 0 && i[3 * 8 + 5] > 0.99f);
        Path ex = p;
        ex.subpaths.push_back(rectPath(4, 0, 8, 8, PathOp::Exclude));
        const std::vector<float> e = pathCoverage(ex, {0, 0, 8, 8});
        CHECK(e[3 * 8 + 3] > 0.99f && e[3 * 8 + 5] == 0 && e[0 * 8 + 5] > 0.99f);
        Path first;
        first.subpaths.push_back(rectPath(2, 2, 6, 6, PathOp::Subtract));
        CHECK(pathCoverage(first, {0, 0, 8, 8})[3 * 8 + 3] > 0.99f);
    }
    // Un cercle en quatre courbes de Bézier : l'aire couverte est celle du disque (à 0,5 % près)
    {
        const double k = 0.5522847498 * 20, cx = 32, cy = 32, r = 20;
        Subpath s;
        s.closed = true;
        s.knots = {Knot{{cx, cy - r}, {cx - k, cy - r}, {cx + k, cy - r}, true}, Knot{{cx + r, cy}, {cx + r, cy - k}, {cx + r, cy + k}, true},
                   Knot{{cx, cy + r}, {cx + k, cy + r}, {cx - k, cy + r}, true}, Knot{{cx - r, cy}, {cx - r, cy + k}, {cx - r, cy - k}, true}};
        Path p;
        p.subpaths.push_back(s);
        const std::vector<float> c = pathCoverage(p, {0, 0, 64, 64});
        double area = 0;
        for (const float v : c) area += v;
        CHECK(std::abs(area - 3.14159265 * r * r) / (3.14159265 * r * r) < 0.005);
        const Mask m = pathMask(p, 64, 64);
        CHECK(m.at(32, 32) == 255 && m.at(2, 2) == 0);
        const Mask hard = pathMask(p, 64, 64, false);
        bool binary = true;
        for (int y = 0; y < 64; ++y)
            for (int x = 0; x < 64; ++x) binary = binary && (hard.at(x, y) == 0 || hard.at(x, y) == 255);
        CHECK(binary);
    }
    // Pair-impair : un carré dans un carré fait un trou
    {
        Path p;
        p.rule = FillRule::EvenOdd;
        p.subpaths.push_back(rectPath(0, 0, 10, 10));
        Subpath inner = rectPath(3, 3, 7, 7);
        p.subpaths.push_back(inner);
        // Chaque sous-tracé est rempli seul puis combiné : le carré intérieur s'ajoute (règle de Photoshop)
        CHECK(pathCoverage(p, {0, 0, 10, 10})[5 * 10 + 5] > 0.99f);
    }
    // Sélection → tracé : un rectangle donne au moins quatre sommets, et le tracé redonne la sélection
    {
        const Mask sel = Mask::rect(40, 30, {5, 5, 30, 20});
        const Path traced = traceSelection(sel, 2);
        CHECK(traced.subpaths.size() == 1);
        const auto& k = traced.subpaths[0].knots;
        CHECK(k.size() >= 4 && k.size() <= 12 && std::count_if(k.begin(), k.end(), [](const Knot& n) { return !n.smooth; }) >= 4);
        const Mask back = pathMask(traced, 40, 30);
        CHECK(back.at(20, 15) == 255 && back.at(2, 2) == 0 && back.at(36, 26) == 0);
        // Un anneau : deux contours, le second exclut (le trou reste vide)
        Mask ring = Mask::rect(40, 40, {5, 5, 30, 30});
        ring.combine(Mask::rect(40, 40, {15, 15, 10, 10}), Mask::Op::Subtract);
        const Path r = traceSelection(ring, 2);
        CHECK(r.subpaths.size() == 2 && r.subpaths[1].op == PathOp::Exclude);
        const Mask rb = pathMask(r, 40, 40);
        CHECK(rb.at(8, 8) == 255 && rb.at(20, 20) == 0);
        CHECK(traceSelection(Mask(), 2).empty());
    }
    // Édition des points : ajouter un point au milieu d'une courbe ne la change pas ; le retirer rend 3 points
    {
        Subpath s;
        s.knots = {Knot{{0, 0}, {0, 0}, {0, -40}, false}, Knot{{100, 0}, {100, -40}, {100, 0}, false}};
        const PathPoint mid = segmentPoint(s, 0, 0.5);
        const auto hit = hitSegment(s, {mid.x, mid.y + 2}, 4);
        CHECK(hit && hit->first == 0 && std::abs(hit->second - 0.5) < 0.02);
        CHECK(!hitSegment(s, {50, 50}, 4));
        // Maj sur une tangente seule : mesures de PhotoCraft (2eab0188b3)
        CHECK((lockHandle({300, 300}, {360, 325}) == PathPoint{360, 360}));
        CHECK((lockHandle({300, 300}, {222, 440}) == PathPoint{222, 378}));
        CHECK((lockHandle({300, 300}, {360, 310}) == PathPoint{360, 300}) && (lockHandle({300, 300}, {310, 360}) == PathPoint{300, 360}));
        Subpath split = s;
        const size_t k = insertKnot(split, 0, 0.5);
        CHECK(k == 1 && split.knots.size() == 3 && split.knots[1].smooth);
        for (const double t : {0.1, 0.3, 0.45}) {
            const PathPoint before = segmentPoint(s, 0, t);    // sur la courbe d'origine
            const PathPoint after = segmentPoint(split, 0, t * 2); // le même point, sur la première moitié
            CHECK(std::abs(before.x - after.x) < 1e-9 && std::abs(before.y - after.y) < 1e-9);
        }
        deleteKnot(split, 1);
        CHECK(split.knots.size() == 2);
        // Segment droit : le point ajouté est un sommet, là où le paramètre place le point de la courbe
        Subpath line;
        line.knots = {Knot::corner(0, 0), Knot::corner(10, 0)};
        const PathPoint at = segmentPoint(line, 0, 0.3);
        insertKnot(line, 0, 0.3);
        CHECK(!line.knots[1].smooth && line.knots[1].anchor == at && at.y == 0 && line.knots[1].in == line.knots[1].anchor);
    }
    // Plume libre : un L tracé à main levée garde son sommet, une courbe douce reste avec peu de points
    {
        std::vector<PathPoint> pts;
        for (int i = 0; i <= 50; ++i) pts.push_back({static_cast<double>(i), 0});
        for (int i = 1; i <= 50; ++i) pts.push_back({50, static_cast<double>(i)});
        const Subpath l = fitFreehand(pts, 2, false);
        CHECK(l.knots.size() >= 3 && l.knots.size() <= 6);
        CHECK(std::any_of(l.knots.begin(), l.knots.end(), [](const Knot& k) { return std::hypot(k.anchor.x - 50, k.anchor.y) < 3 && !k.smooth; }));
        CHECK(l.knots.front().anchor == (PathPoint{0, 0}) && l.knots.back().anchor == (PathPoint{50, 50}));
        std::vector<PathPoint> arc;
        for (int i = 0; i <= 90; ++i) arc.push_back({100 * std::cos(i * 3.14159265 / 180), 100 * std::sin(i * 3.14159265 / 180)});
        const Subpath a = fitFreehand(arc, 1, false);
        CHECK(a.knots.size() >= 2 && a.knots.size() <= 4);
        for (int i = 0; i <= 10; ++i) {
            const PathPoint q = segmentPoint(a, 0, i / 10.0);
            if (a.knots.size() == 2) CHECK(std::abs(std::hypot(q.x, q.y) - 100) < 1.5);
        }
    }
    // Les tracés suivent le recadrage, la taille de l'image et les rotations
    {
        Document d(100, 50);
        d.addLayer("Calque 1");
        NamedPath np{"Tracé 1", {}, false};
        np.path.subpaths.push_back(rectPath(10, 10, 20, 20));
        d.paths.push_back(np);
        cropDocument(d, {5, 5, 60, 40}, true);
        CHECK(d.paths[0].path.subpaths[0].knots[0].anchor == (PathPoint{5, 5}));
        resizeDocument(d, 120, 80, Resample::Bilinear);
        CHECK(d.paths[0].path.subpaths[0].knots[0].anchor == (PathPoint{10, 10}));
        turnDocument(d, Turn::Rotate90Cw); // 120 × 80 → 80 × 120 : (x, y) → (80 − y, x)
        CHECK(d.paths[0].path.subpaths[0].knots[0].anchor == (PathPoint{70, 10}));
        turnDocument(d, Turn::FlipHorizontal);
        CHECK(d.paths[0].path.subpaths[0].knots[0].anchor == (PathPoint{10, 10}));
    }
    // Les tracés suivent l'historique et le fichier
    {
        Document d(40, 30);
        d.addLayer("Calque 1");
        History h;
        h.reset(d, "Ouvrir");
        NamedPath np{"Tracé 1", {}, false};
        np.path.subpaths.push_back(rectPath(1, 2, 30, 20));
        np.path.subpaths[0].knots[1].out = {33, 4};
        d.paths.push_back(np);
        d.activePath = 0;
        h.push(d, "Nouveau tracé");
        d.paths.clear();
        d.activePath = -1;
        h.revert(d);
        CHECK(d.paths.size() == 1 && d.activePath == 0 && d.paths[0].path == np.path);
        CHECK(h.undo(d) && d.paths.empty());
        CHECK(h.redo(d));
        const std::vector<uint8_t> bytes = encodeDocument(d);
        std::string error;
        Document back;
        CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
        CHECK(back.paths.size() == 1 && back.paths[0].name == "Tracé 1" && back.paths[0].path == np.path && back.activePath == 0);
    }
}

// Polygone étiré dans son cadre et flèches d'un seul contour (valeurs mesurées de PhotoCraft)
static void testPolygonBoxAndArrowOutline()
{
    const auto same = [](const Path& p, const std::vector<PathPoint>& want, double tol) {
        if (p.subpaths.size() != 1 || p.subpaths[0].knots.size() != want.size()) return false;
        const std::vector<Knot>& k = p.subpaths[0].knots;
        for (size_t i = 0; i < want.size(); ++i)
            if (std::abs(k[i].anchor.x - want[i].x) > tol || std::abs(k[i].anchor.y - want[i].y) > tol) return false;
        return true;
    };
    const std::vector<PathPoint> five = {{500, 300}, {600, 338.2}, {561.8, 400}, {438.2, 400}, {400, 338.2}};
    CHECK(same(polygonInBox(400, 300, 200, 100, 3, 1), {{500, 300}, {600, 400}, {400, 400}}, 0.05));
    CHECK(same(polygonInBox(400, 300, 200, 100, 4, 1), {{600, 300}, {600, 400}, {400, 400}, {400, 300}}, 0.05));
    CHECK(same(polygonInBox(400, 300, 200, 100, 5, 1), five, 0.05) && same(polygonInBox(600, 400, -200, -100, 5, 1), five, 0.05));
    CHECK(same(polygonInBox(400, 300, 200, 100, 6, 1), {{550, 300}, {600, 350}, {550, 400}, {450, 400}, {400, 350}, {450, 300}}, 0.05));
    for (const double ratio : {0.5, 0.9, 0.99}) { // étoile : les sommets intérieurs restent dans le cadre
        const std::array<double, 4> b = *polygonInBox(400, 300, 200, 100, 3, ratio).controlBounds();
        CHECK(std::abs(b[0] - 400) < 1e-9 && std::abs(b[1] - 300) < 1e-9 && std::abs(b[2] - 600) < 1e-9 && std::abs(b[3] - 400) < 1e-9);
    }
    CHECK(same(lineShape({400, 300}, {600, 300}, 4, false, true, 5, 10, 0),
               {{400, 302}, {400, 298}, {590, 298}, {590, 297.5}, {600, 300}, {590, 302.5}, {590, 302}}, 0.01));
    CHECK(same(lineShape({400, 300}, {600, 300}, 4, true, true, 5, 10, 50),
               {{409, 302}, {410, 302.5}, {400, 300}, {410, 297.5}, {409, 298}, {591, 298}, {590, 297.5}, {600, 300}, {590, 302.5}, {591, 302}}, 0.01));
    CHECK(same(lineShape({400, 300}, {600, 300}, 5, false, true, 5, 10, 0), {{400, 302.5}, {400, 297.5}, {590, 297.5}, {600, 300}, {590, 302.5}}, 0.01));
    // Tête dont le creux dépasse l'autre bout : trait et tête restent séparés
    CHECK(lineShape({0, 0}, {10, 0}, 6, false, true, 5, 10, -50).subpaths.size() == 2);
    CHECK(lineShape({0, 0}, {20, 0}, 6, false, true, 5, 10, -50).subpaths.size() == 1);
}

// Formes dynamiques : règles de transform_shape de PhotoCraft, suivi par le masque vectoriel, retouche, format natif
static void testLiveShapes()
{
    using img::LiveShape;
    const LiveShape r = img::liveRect(110, 70, -100, -50, {10, 4, 0, 6});
    CHECK(r.rect == (std::array<double, 4>{10, 20, 100, 50}));
    CHECK(img::livePath(r) == img::roundedRectShape(10, 20, 100, 50, {10, 4, 0, 6}));
    // Translation et échelle positive : cadre suivi, rayons multipliés par la plus petite échelle
    auto t = img::transformLive(r, {2, 0, 0, 3, 5, 7});
    CHECK(t && t->rect == (std::array<double, 4>{25, 67, 200, 150}) && t->radii == (std::array<double, 4>{20, 8, 0, 12}));
    // Symétrie : seulement si les rayons sont égaux
    CHECK(!img::transformLive(r, {-1, 0, 0, 1, 0, 0}));
    // followLiveShape : un tracé déplacé à la main reste la forme, un autre devient un tracé normal
    {
        img::VectorMask m;
        img::setLiveShape(m, r);
        img::followLiveShape(m);
        CHECK(img::liveShape(m) && *img::liveShape(m) == r);
        m.path = img::livePath(img::liveRect(30, 20, 100, 50, r.radii));
        img::followLiveShape(m);
        CHECK(img::liveShape(m) && img::liveShape(m)->rect[0] == 30);
        m.path.subpaths[0].knots.pop_back();
        img::followLiveShape(m);
        CHECK(!m.live && !img::liveShape(m));
    }
    const LiveShape even = img::liveRect(0, 0, 40, 20, {5, 5, 5, 5});
    t = img::transformLive(even, {0, 1, -1, 0, 100, 0}); // quart de tour
    CHECK(t && t->rect == (std::array<double, 4>{80, 0, 20, 40}) && t->radii[0] == 5);
    const LiveShape e = img::liveEllipse(0, 0, 30, 10);
    CHECK(img::transformLive(e, {-1, 0, 0, 1, 30, 0}));
    // Rotation quelconque : plus de forme dynamique
    const double c = std::cos(0.3), sn = std::sin(0.3);
    CHECK(!img::transformLive(e, {c, sn, -sn, c, 0, 0}));
    // Reconnue d'après le tracé de l'outil
    CHECK(img::liveFromPath(LiveShape::Kind::Rect, img::roundedRectShape(10, 20, 100, 50, {10, 4, 0, 6}), {10, 4, 0, 6}) == std::optional(r));
    CHECK(!img::liveFromPath(LiveShape::Kind::Rect, img::ellipseShape(0, 0, 10, 10)));
    CHECK(img::liveFromPath(LiveShape::Kind::Ellipse, img::ellipseShape(0, 0, 10, 10)));
    // Masque vectoriel : la transformation suivie garde la forme, une retouche du tracé l'annule
    img::VectorMask m;
    img::setLiveShape(m, r);
    CHECK(img::liveShape(m) && *img::liveShape(m) == r);
    img::translateVectorMask(m, 3, 4);
    CHECK(img::liveShape(m) && img::liveShape(m)->rect[0] == 13 && img::liveShape(m)->rect[1] == 24);
    img::mapVectorMask(m, [](double x, double y) { return std::pair{x * 2, y * 2}; });
    CHECK(img::liveShape(m) && img::liveShape(m)->rect[2] == 200 && img::liveShape(m)->radii[0] == 20);
    img::mapVectorMask(m, [](double x, double y) { return std::pair{x + y * y * 0.001, y}; }); // une déformation
    CHECK(!img::liveShape(m));
    img::setLiveShape(m, e);
    m.path.subpaths[0].knots[0].anchor.x += 1;
    CHECK(!img::liveShape(m));
    // Format natif : la forme dynamique est gardée
    img::Document d(200, 100);
    d.addLayer("Rectangle 1");
    img::Layer& l = d.layer(0);
    l.shape = true;
    l.fill = std::make_shared<const img::FillContent>();
    l.vmask = img::VectorMask{};
    img::setLiveShape(*l.vmask, r);
    const auto bytes = img::encodeDocument(d);
    img::Document back;
    std::string error;
    CHECK(img::decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.layer(0).vmask && img::liveShape(*back.layer(0).vmask) && *img::liveShape(*back.layer(0).vmask) == r);
    // Triangle, polygone, étoile, trait : leur tracé est celui des outils ; échelle gardée, symétrie non
    const LiveShape tri = img::liveTriangle(600, 400, -200, -100, 20);
    CHECK(img::livePath(tri) == img::roundCorners(img::triangleShape(400, 300, 200, 100), 20));
    t = img::transformLive(tri, {2, 0, 0, 2, 0, 0});
    CHECK(t && t->rect == (std::array<double, 4>{800, 600, 400, 200}) && t->cornerRadius == 40);
    CHECK(!img::transformLive(tri, {-1, 0, 0, 1, 0, 0}));
    const LiveShape star = img::livePolygon(0, 0, 100, 100, 5, 0.5, 4, false);
    CHECK(img::livePath(star).subpaths[0].knots.size() > 10); // pointes arrondies
    CHECK(img::liveIfMatches(star, img::livePath(star)) && !img::liveIfMatches(star, img::livePath(img::livePolygon(0, 0, 100, 100, 6, 0.5, 4, false))));
    // Trait : symétrie gardée ; rotation quelconque seulement avec des pointes de flèche
    const LiveShape line = img::liveLine({0, 10}, {100, 10}, 4);
    CHECK(img::livePath(line) == img::lineShape({0, 10}, {100, 10}, 4));
    t = img::transformLive(line, {1, 0, 0, 3, 0, 0}); // échelle en travers : l'épaisseur suit
    CHECK(t && t->weight == 12 && t->to == (std::array<double, 2>{100, 30}));
    CHECK(img::transformLive(line, {-1, 0, 0, 1, 0, 0}));
    t = img::transformLive(line, {c, sn, -sn, c, 0, 0}); // rotation : le trait reste dynamique
    CHECK(t && std::abs(t->weight - 4) < 1e-9 && std::abs(t->to[0] - (100 * c - 10 * sn)) < 1e-9);
    CHECK(!img::transformLive(line, {1, 0.2, 0, 1, 0, 0})); // cisaillement : non
    // Repère du trait : longueur et épaisseur ; L et H depuis le départ et le bord haut du cadre du trait
    CHECK(img::lineFrameSize(line) == std::optional(std::pair{100.0, 4.0}));
    CHECK(img::lineFrameSize(img::liveLine({0, 0}, {100, 0}, 4, false, true, 20, 30, 10)) == std::optional(std::pair{100.0, 20.0}));
    {
        const auto fm = img::lineFrameScale(line, 200, 8);
        CHECK(fm);
        t = img::transformLive(line, *fm);
        CHECK(t && std::abs(t->to[0] - 200) < 1e-9 && std::abs(t->from[1] - 12) < 1e-9 && std::abs(t->weight - 8) < 1e-9);
        const LiveShape diag = img::liveLine({0, 0}, {30, 40}, 2);
        const auto dm = img::lineFrameScale(diag, 100, 6);
        t = dm ? img::transformLive(diag, *dm) : std::nullopt;
        CHECK(t && img::lineFrameSize(*t) && std::abs(img::lineFrameSize(*t)->first - 100) < 1e-9 && std::abs(t->weight - 6) < 1e-9);
        CHECK(std::abs(img::lineAngle(diag) - std::atan2(40.0, 30.0) * 180 / std::numbers::pi) < 1e-9);
        CHECK(!img::lineFrameScale(line, 0, 4) && !img::lineFrameScale(tri, 10, 10));
    }
    const LiveShape arrow = img::liveLine({0, 0}, {100, 0}, 4, false, true, 20, 30, 10);
    t = img::transformLive(arrow, {2 * c, 2 * sn, -sn, c, 0, 0}); // ×2 le long du trait, ×1 en travers
    CHECK(t && std::abs(t->arrowLength - 60) < 1e-9 && std::abs(t->weight - 4) < 1e-9 && std::abs(t->arrowWidth - 20) < 1e-9);
    // Format natif pour chaque genre
    for (const LiveShape& k : {tri, star, arrow}) {
        img::setLiveShape(*d.layer(0).vmask, k);
        const auto kb = img::encodeDocument(d);
        img::Document kback;
        CHECK(img::decodeDocument(kb.data(), kb.size(), kback, error));
        CHECK(kback.layer(0).vmask && img::liveShape(*kback.layer(0).vmask) && *img::liveShape(*kback.layer(0).vmask) == k);
    }
    // PSD (bloc vogk) : rectangle, rectangle arrondi, ellipse, trait et trait à flèches relus ; pas d'origine pour un
    // triangle ou un polygone
    for (const LiveShape& k : {img::liveRect(1, 2, 30, 40, {}), r, e, line, arrow}) {
        const auto b = img::psd::vogkBytes(k, 72);
        CHECK(b && img::psd::liveFromVogk(*b) == std::optional(k));
    }
    CHECK(!img::psd::vogkBytes(tri, 72) && !img::psd::vogkBytes(star, 72));
    CHECK(!img::psd::liveFromVogk({}) && !img::psd::liveFromVogk(std::vector<uint8_t>(40, 0xff)));
    {
        img::Document pd(200, 100);
        pd.addLayer("Rectangle 1");
        img::Layer& pl = pd.layer(0);
        pl.shape = true;
        img::FillContent red;
        red.kind = img::FillContent::Kind::Solid;
        red.color = {1, 0, 0};
        pl.fill = std::make_shared<const img::FillContent>(red);
        pl.vmask = img::VectorMask{};
        img::setLiveShape(*pl.vmask, r);
        const auto psd = img::writePsd(pd, error);
        img::Document pback;
        CHECK(!psd.empty() && img::readPsd(psd, pback, error));
        CHECK(pback.layer(0).vmask && img::liveShape(*pback.layer(0).vmask) && *img::liveShape(*pback.layer(0).vmask) == r);
        // Le tracé retouché : l'origine disparaît du fichier réécrit
        pback.layer(0).vmask->path.subpaths[0].knots.pop_back();
        const auto again = img::writePsd(pback, error);
        img::Document third;
        CHECK(!again.empty() && img::readPsd(again, third, error) && third.layer(0).vmask && !third.layer(0).vmask->live);
    }
    {
        // Masque vectoriel d'un groupe : gardé par le PSD
        img::Document gd(100, 100);
        gd.addLayer("fond");
        gd.addGroup("G");
        gd.setActive(1);
        gd.addLayer("dedans");
        const int g = gd.layerCount() - 1;
        CHECK(gd.isGroup(g));
        gd.layer(g).vmask.emplace().path = img::rectShape(10, 20, 30, 40);
        gd.layer(g).vmask->inverted = true;
        const auto psd = img::writePsd(gd, error);
        img::Document back;
        CHECK(!psd.empty() && img::readPsd(psd, back, error));
        int found = -1;
        for (int k = 0; k < back.layerCount(); ++k)
            if (back.isGroup(k)) found = k;
        CHECK(found >= 0 && back.layer(found).vmask);
        if (found >= 0 && back.layer(found).vmask) {
            const auto got = back.layer(found).vmask->path.controlBounds(), want = gd.layer(g).vmask->path.controlBounds();
            CHECK(back.layer(found).vmask->inverted && got && want);
            for (size_t c = 0; got && want && c < 4; ++c) CHECK(std::abs((*got)[c] - (*want)[c]) < 0.01);
        }
    }
}

static void testShapesAndVectorMasks()
{
    const auto near = [](PathPoint p, double x, double y) { return std::abs(p.x - x) < 1e-3 && std::abs(p.y - y) < 1e-3; };
    // Triangle arrondi de 20 px (valeurs de PhotoCraft)
    const Path tri = roundCorners(triangleShape(400, 300, 200, 100), 20);
    const double want[6][2] = {{485.858, 314.142}, {514.142, 314.142}, {565.858, 365.858}, {551.716, 400}, {448.284, 400}, {434.142, 365.858}};
    CHECK(tri.subpaths[0].knots.size() == 6);
    for (size_t i = 0; i < 6; ++i) CHECK(near(tri.subpaths[0].knots[i].anchor, want[i][0], want[i][1]));
    CHECK(triangleShape(600, 400, -200, -100) == triangleShape(400, 300, 200, 100));
    CHECK(roundCorners(triangleShape(400, 300, 200, 100), 1e9).subpaths[0].knots.size() == 6);
    // Polygone à trois côtés inscrit
    const Path poly = polygonShape(400, 300, 200, 100, 3, 1);
    CHECK(near(poly.subpaths[0].knots[0].anchor, 500, 300) && near(poly.subpaths[0].knots[1].anchor, 586.603, 375) &&
          near(poly.subpaths[0].knots[2].anchor, 413.397, 375));
    CHECK(polygonShape(0, 0, 100, 100, 5, 0.5).subpaths[0].knots.size() == 10); // étoile : sommets intérieurs
    // Ellipse : aire de π r², rectangle arrondi : coins coupés
    {
        const std::vector<float> c = pathCoverage(ellipseShape(10, 10, 80, 80), {0, 0, 100, 100});
        double area = 0;
        for (float v : c) area += v;
        CHECK(std::abs(area - std::numbers::pi * 1600) < 4);
        const std::vector<float> r = pathCoverage(roundedRectShape(0, 0, 100, 100, {20, 20, 20, 20}), {0, 0, 100, 100});
        CHECK(r[0] == 0 && r[50 * 100 + 50] == 1);
        CHECK(roundedRectShape(0, 0, 100, 50, {100, 100, 0, 0}).subpaths[0].knots.size() == 3); // rayons réduits à 50 : demi-disque
    }
    // Trait de 4 px et flèche (taille de tête au-delà de l'interface gardée, test de PhotoCraft)
    {
        const Path l = lineShape({0, 10}, {100, 10}, 4);
        CHECK(near(l.subpaths[0].knots[0].anchor, 0, 12) && near(l.subpaths[0].knots[2].anchor, 100, 8));
        const Path arrow = lineShape({0, 0}, {20000, 0}, 8, false, true, 5200, 5200, 0);
        CHECK(arrow.subpaths.size() == 1 && arrow.subpaths[0].knots.size() == 7 && near(arrow.subpaths[0].knots[5].anchor, 14800, 2600));
        CHECK(lineShape({1.5e308, 0}, {1.5e308, 200}, 8, false, true, 1e308, 50, 0).subpaths.empty());
    }
    // Masque vectoriel : le calque n'apparaît que dans le tracé ; vide : tout ; vide et inversé : rien
    {
        Document d(40, 40);
        d.addLayer("Calque 1");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 0, 0, 255});
        d.layer(0).vmask = VectorMask{rectShape(10, 10, 20, 20)};
        CHECK(compositeAt(d, 15, 15).a == 255 && compositeAt(d, 5, 5).a == 0);
        d.layer(0).vmask->inverted = true;
        CHECK(compositeAt(d, 15, 15).a == 0 && compositeAt(d, 5, 5).a == 255);
        d.layer(0).vmask = VectorMask{};
        CHECK(compositeAt(d, 5, 5).a == 255);
        d.layer(0).vmask->inverted = true;
        CHECK(compositeAt(d, 5, 5).a == 0);
        d.layer(0).vmask->enabled = false;
        CHECK(compositeAt(d, 5, 5).a == 255);
        // Le masque lié suit le déplacement du calque ; il est enregistré et relu
        d.layer(0).vmask = VectorMask{rectShape(10, 10, 20, 20)};
        d.layer(0).shape = true;
        d.moveLayerBy(0, 5, 0);
        CHECK(d.layer(0).vmask->path.subpaths[0].knots[0].anchor == (PathPoint{15, 10}));
        const std::vector<uint8_t> bytes = encodeDocument(d);
        Document back(1, 1);
        std::string error;
        CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
        CHECK(back.layer(0).vmask && back.layer(0).shape && back.layer(0).vmask->path == d.layer(0).vmask->path);
        // Rotation du calque : le tracé tourne avec lui
        turnLayer(d.layer(0), Turn::FlipHorizontal);
        CHECK(d.layer(0).vmask->path.subpaths[0].knots[0].anchor.x != 15);
        // Fusion vers le bas : le masque vectoriel est appliqué aux pixels
        Document m(40, 40);
        m.addLayer("Calque 1");
        m.addLayer("Calque 2");
        m.layer(1).pixels.fillRect(m.bounds(), {0, 0, 255, 255});
        m.layer(1).vmask = VectorMask{rectShape(0, 0, 10, 10)};
        m.setActive(1);
        CHECK(m.mergeDown(1));
        CHECK(m.layer(0).pixels.pixel(5, 5).b == 255 && m.layer(0).pixels.pixel(20, 20).a == 0 && !m.layer(0).vmask);
    }
}

// Créer une forme personnalisée : rien pour un tracé sans surface (PhotoCraft #14295)
static void testShapeRefusal()
{
    const auto line = [](std::vector<Knot> knots, bool closed, PathOp op = PathOp::Combine) {
        Subpath s;
        s.closed = closed;
        s.knots = std::move(knots);
        s.op = op;
        return s;
    };
    const auto square = [&](double x, double y, double w, PathOp op) {
        return line({Knot::corner(x, y), Knot::corner(x + w, y), Knot::corner(x + w, y + w), Knot::corner(x, y + w)}, true, op);
    };
    const auto of = [](std::vector<Subpath> subs) {
        Path p;
        p.subpaths = std::move(subs);
        return shapeRefusal(p);
    };
    CHECK(of({}) == ShapeRefusal::Empty);
    CHECK(of({line({Knot::corner(40, 30)}, false)}) == ShapeRefusal::Empty);
    CHECK(of({line({Knot::corner(10, 10), Knot::corner(60, 35), Knot::corner(110, 60)}, false)}) == ShapeRefusal::Empty);
    CHECK(of({square(20, 20, 30, PathOp::Subtract)}) == ShapeRefusal::SubtractOnly);
    CHECK(of({square(20, 20, 1, PathOp::Combine)}) == ShapeRefusal::None);
    // Ancrages sur une droite, mais des tangentes qui bombent : il y a une surface ; un nœud papillon aussi
    Knot a = Knot::corner(10, 10), b = Knot::corner(60, 10);
    a.out = {20, 40};
    b.in = {50, 40};
    CHECK(of({line({a, b}, false)}) == ShapeRefusal::None);
    CHECK(of({line({Knot::corner(0, 0), Knot::corner(10, 10), Knot::corner(10, 0), Knot::corner(0, 10)}, true)}) == ShapeRefusal::None);
}

static void testShapeLibrary()
{
    const std::vector<ShapeGroup> groups = builtinShapes();
    CHECK(groups.size() == 5);
    size_t n = 0;
    for (const ShapeGroup& g : groups) n += g.items.size();
    CHECK(n == 34); // toutes les formes de PhotoCraft se lisent
    // Anneau : un disque moins un trou ; son aire est π (50² − 32²)
    const ShapePreset* ring = nullptr;
    for (const ShapeGroup& g : groups)
        for (const ShapePreset& sp : g.items)
            if (sp.name == "Anneau") ring = &sp;
    CHECK(ring && ring->path.subpaths.size() == 2 && ring->path.subpaths[1].op == PathOp::Subtract);
    {
        const std::vector<float> c = pathCoverage(ring->path, {0, 0, 100, 100});
        double area = 0;
        for (float v : c) area += v;
        CHECK(std::abs(area - std::numbers::pi * (2500 - 1024)) < 10);
        CHECK(c[50 * 100 + 50] == 0); // le trou
    }
    // Aller-retour par le texte : même couverture
    for (const ShapeGroup& g : groups)
        for (const ShapePreset& sp : g.items) {
            const auto back = parseShape(shapeToText(sp.path));
            CHECK(back.has_value());
            if (!back) continue;
            const std::vector<float> a1 = pathCoverage(sp.path, {0, 0, 100, 100}), a2 = pathCoverage(*back, {0, 0, 100, 100});
            double diff = 0;
            for (size_t i = 0; i < a1.size(); ++i) diff += std::abs(a1[i] - a2[i]);
            CHECK(diff < 1);
        }
    CHECK(!parseShape("L 1 2").has_value() && !parseShape("").has_value() && !parseShape("M 1 x").has_value());
    // Ajustement : la forme remplit le cadre, ou garde ses proportions au centre
    const Path diamond = *parseShape("M 50 0 L 90 50 L 50 100 L 10 50 Z"); // 80 × 100
    const auto b1 = fitPath(diamond, 0, 0, 200, 100, false).controlBounds();
    CHECK(b1 && std::abs((*b1)[0]) < 1e-9 && std::abs((*b1)[2] - 200) < 1e-9 && std::abs((*b1)[3] - 100) < 1e-9);
    const auto b2 = fitPath(diamond, 0, 0, 200, 100, true).controlBounds();
    CHECK(b2 && std::abs((*b2)[0] - 60) < 1e-9 && std::abs((*b2)[2] - 140) < 1e-9);
}

static void testTextLayers()
{
    TextContent t;
    t.text = "Bonjour le monde, voici un très long texte qui dépasse\nDeuxième ligne";
    t.family = "DejaVu Sans";
    t.size = 36;
    t.color = {1, 0, 0};
    t.align = TextContent::Align::Center;
    t.vertical = true;
    t.box = true;
    t.boxW = 200;
    t.boxH = 80;
    t.m = {1, 0, 0, 1, 10, 20};
    // Réglages du panneau Caractère, gardés à l'enregistrement
    t.leading = 40;
    t.tracking = -25;
    t.kerning = TextContent::Kerning::Zero;
    t.hscale = 80;
    t.vscale = 120;
    t.baselineShift = -3.5f;
    t.styles = TextContent::FauxBold | TextContent::AllCaps | TextContent::Superscript;
    // Réglages du panneau Paragraphe
    t.justify = TextContent::Justify::LastCenter;
    t.indentLeft = 5;
    t.indentRight = 6;
    t.indentFirst = -7;
    t.spaceBefore = 8;
    t.spaceAfter = 9;
    // OpenType
    t.openType = TextContent::Dlig | TextContent::Tnum | TextContent::Onum;
    t.stylisticSets = 1u << 19;
    // Déformation
    t.warpStyle = 10; // Onde
    t.warpVertical = true;
    t.warpBend = -30;
    t.warpHDistort = 12;
    t.warpVDistort = -5;
    {
        // Un texte de la version 1 (sans ces réglages) se relit avec leurs valeurs par défaut
        TextContent plain = t;
        plain.leading = 0;
        plain.tracking = 0;
        plain.kerning = TextContent::Kerning::Metrics;
        plain.hscale = plain.vscale = 100;
        plain.baselineShift = 0;
        plain.styles = 0;
        plain.justify = TextContent::Justify::None;
        plain.indentLeft = plain.indentRight = plain.indentFirst = plain.spaceBefore = plain.spaceAfter = 0;
        plain.openType = TextContent::Liga; // ligatures standard par défaut
        plain.stylisticSets = 0;
        plain.warpStyle = 0;
        plain.warpVertical = false;
        plain.warpBend = 50;
        plain.warpHDistort = plain.warpVDistort = 0;
        std::vector<uint8_t> v1 = encodeText(plain);
        v1.resize(v1.size() - (4 + 4 + 1 + 4 + 4 + 4 + 1) - (1 + 5 * 4 + 1) - 8 - (2 + 3 * 4));
        v1[0] = 1;
        const auto old = decodeText(v1.data(), v1.size());
        CHECK(old && *old == plain);
    }
    // Nom : toutes les lignes bout à bout, 63 caractères au plus (PhotoCraft 634163dd5d)
    CHECK(t.layerName() == "Bonjour le monde, voici un très long texte qui dépasseDeuxième ");
    const std::vector<uint8_t> bytes = encodeText(t);
    const auto back = decodeText(bytes.data(), bytes.size());
    CHECK(back && *back == t);
    CHECK(!decodeText(bytes.data(), bytes.size() - 3));
    {
        // Le romain tourné (PhotoCraft #16375) est relu
        TextContent turned = t;
        turned.openType |= CharStyle::RotateRoman | CharStyle::Jalt; // et les variantes de justification
        const std::vector<uint8_t> raw = encodeText(turned);
        const auto again = decodeText(raw.data(), raw.size());
        CHECK(again && again->hasFeature(CharStyle::RotateRoman) && again->hasFeature(CharStyle::Jalt));
    }
    {
        // Langue (PhotoCraft) : par plage, relue ; Kana et Italiques romains ne s'écrivent que dans le texte japonais
        CHECK(CharStyle{.language = "ja"}.japanese() && CharStyle{.language = "ja-JP"}.japanese() && !CharStyle{.language = "jam"}.japanese() &&
              !CharStyle{.language = "fr"}.japanese() && !CharStyle{}.japanese());
        TextContent mixed;
        mixed.text = "abcdef";
        mixed.language = "fr";
        mixed.restyle(3, 6, [](CharStyle& c) { c.language = "ja"; });
        CHECK(mixed.charRuns().size() == 2 && mixed.styleAt(4).language == "ja");
        const std::vector<uint8_t> raw = encodeText(mixed);
        const auto again = decodeText(raw.data(), raw.size());
        CHECK(again && *again == mixed);
        CharPatch kana;
        kana.openType = CharStyle::Hkna | CharStyle::Jp78;
        kana.value.openType = CharStyle::Hkna | CharStyle::Jp78;
        mixed.restyle([&](CharStyle& c) { kana.apply(c); });
        CHECK(!mixed.styleAt(0).hasFeature(CharStyle::Hkna) && mixed.styleAt(0).hasFeature(CharStyle::Jp78));
        CHECK(mixed.styleAt(4).hasFeature(CharStyle::Hkna) && mixed.styleAt(4).hasFeature(CharStyle::Jp78));
        CharPatch lang;
        lang.fields = CharPatch::Language;
        lang.value.language = "de-DE";
        CHECK(CharPatch::between(mixed.styleAt(0), mixed.styleAt(4)).fields & CharPatch::Language);
        mixed.restyle([&](CharStyle& c) { lang.apply(c); });
        CHECK(mixed.styleAt(4).language == "de-DE");
        // Sans langue, un texte d'un seul style reste au format 6
        TextContent plain;
        plain.text = "a";
        CHECK(encodeText(plain)[0] == 6);
    }
    {
        // Chiffres (PhotoCraft #10996) : par plage, relus (format 9) ; un style d'un seul tenant aussi
        TextContent digits;
        digits.text = "Room 42 et 7";
        digits.restyle(5, 7, [](CharStyle& c) { c.digits = CharStyle::Digits::Devanagari; });
        CHECK(digits.charRuns().size() == 3 && digits.styleAt(6).digits == CharStyle::Digits::Devanagari);
        std::vector<uint8_t> raw = encodeText(digits);
        CHECK(raw[0] == 9);
        auto again = decodeText(raw.data(), raw.size());
        CHECK(again && *again == digits);
        TextContent whole;
        whole.text = "42";
        whole.digits = CharStyle::Digits::Persian;
        raw = encodeText(whole);
        again = decodeText(raw.data(), raw.size());
        CHECK(again && again->digits == CharStyle::Digits::Persian);
        CharPatch pick;
        pick.fields = CharPatch::Digits;
        pick.value.digits = CharStyle::Digits::ArabicIndic;
        CHECK(CharPatch::between(whole, digits).fields & CharPatch::Digits);
        digits.restyle([&](CharStyle& c) { pick.apply(c); });
        CHECK(digits.charRuns().size() == 1 && digits.digits == CharStyle::Digits::ArabicIndic);
    }
    // Transformation : × 2 puis déplacement ; unmap revient au point de départ
    t.transform({2, 0, 0, 2, 5, 0});
    CHECK(t.map(1, 1) == (std::pair<double, double>{2 * 11 + 5, 2 * 21}));
    const auto u = t.unmap(27, 42);
    CHECK(u && std::abs(u->first - 1) < 1e-9 && std::abs(u->second - 1) < 1e-9);
    // Le texte suit le déplacement du calque, la taille de l'image et le fichier
    Document d(100, 100);
    d.addLayer("Texte");
    TextContent plain;
    plain.text = "A";
    d.layer(0).text = std::make_shared<const TextContent>(plain);
    d.moveLayerBy(0, 3, 4);
    CHECK(d.layer(0).text->m[4] == 3 && d.layer(0).text->m[5] == 4);
    resizeDocument(d, 200, 200, Resample::Bilinear);
    CHECK(std::abs(d.layer(0).text->m[0] - 2) < 1e-9 && std::abs(d.layer(0).text->m[4] - 6) < 1e-9);
    turnLayer(d.layer(0), Turn::FlipHorizontal); // sans pixels ni masque : rien
    const std::vector<uint8_t> file = encodeDocument(d);
    Document e(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), e, error) && e.layer(0).text && *e.layer(0).text == *d.layer(0).text);
}

static void testTextNamesAndScale()
{
    // Noms : valeurs des tests de PhotoCraft (634163dd5d)
    TextContent t;
    const auto name = [&t](const std::string& text) {
        t.text = text;
        return t.layerName();
    };
    const auto repeat = [](const std::string& s, int n) {
        std::string r;
        for (int i = 0; i < n; ++i) r += s;
        return r;
    };
    CHECK(name("Hello\nB CA") == "HelloB CA");
    CHECK(name("  Hello  \n\n B CA  ") == "HelloB CA");
    CHECK(name("Hello\u2028world") == "Helloworld");
    CHECK(name("\n\n") == "Calque de texte" && name("") == "Calque de texte");
    CHECK(name(repeat("é", 40) + "\n" + repeat("ü", 40)) == repeat("é", 40) + repeat("ü", 23));
    CHECK(name(repeat("a", 200)) == repeat("a", 63));
    // Le nom suit encore le texte : la règle actuelle et celle d'avant (première ligne) ; « Calque 3 » non
    t.text = "Hello\nB CA";
    CHECK(t.namedByText("HelloB CA") && t.namedByText("Hello") && !t.namedByText("Calque 3"));
    // Corps et interlignage montrés à l'échelle de la matrice (PhotoCraft f86871389f) : 24 pt agrandis deux fois, 48 pt
    t.size = 24;
    t.leading = 30;
    t.m = {3, 0, 0, 2, 0, 0};
    CHECK(std::abs(t.shownScale() - 2) < 1e-12);
    TextContent shown;
    shown.showCharacterOf(t);
    CHECK(shown.size == 48 && shown.leading == 60);
    shown.size = 36;
    t.takeShownCharacter(shown);
    CHECK(t.size == 18 && t.leading == 30);
    t.m = {0, 0, 0, 0, 0, 0}; // matrice plate : pas d'échelle
    CHECK(t.shownScale() == 1);
}

static void testTextRanges()
{
    // Règles de style_range et replace_text (crates/engine-core/src/cmd/type_cmds.rs)
    TextContent t;
    t.text = "Hello world";
    const auto shape = [&t] {
        std::string s;
        for (const CharRun& r : t.charRuns()) s += std::to_string(r.start) + ":" + std::to_string(static_cast<int>(r.style.size)) + " ";
        return s;
    };
    const auto size = [](float v) { return [v](CharStyle& c) { c.size = v; }; };
    t.restyle(6, 11, size(24));
    CHECK(shape() == "0:12 6:24 ");
    t.restyle(8, 9, size(30));
    CHECK(shape() == "0:12 6:24 8:30 9:24 ");
    t.restyle(8, 9, size(24)); // les voisines identiques se rejoignent
    CHECK(shape() == "0:12 6:24 ");
    t.restyle(3, 3, size(99)); // plage vide : rien
    CHECK(shape() == "0:12 6:24 ");
    // Frappe : le style du caractère d'avant, celui du premier remplacé, ou le premier au début du texte
    TextContent u = t;
    t.replaceText(6, 6, "big ");
    CHECK(t.text == "Hello big world" && shape() == "0:12 10:24 ");
    t = u;
    t.replaceText(8, 8, "X");
    CHECK(shape() == "0:12 6:24 " && t.text == "Hello woXrld");
    t = u;
    t.replaceText(4, 8, "é");
    CHECK(t.text == "Hellérld" && shape() == "0:12 6:24 ");
    t = u;
    t.replaceText(0, 0, "A");
    CHECK(shape() == "0:12 7:24 ");
    t = u;
    t.replaceText(0, 6, ""); // la première plage disparaît
    CHECK(t.text == "world" && shape() == "0:24 " && t.size == 24);
    t.replaceText(0, 5, ""); // tout effacé : le style reste
    CHECK(t.text.empty() && t.size == 24 && t.runs.empty());
    // Valeurs mixtes, et réglages posés sur elles : seuls les champs choisis changent
    t = u;
    t.restyle(0, 5, [](CharStyle& c) { c.styles = CharStyle::FauxBold; });
    CHECK(t.mixed(0, 11).fields == CharPatch::Size && t.mixed(0, 11).styles == CharStyle::FauxBold);
    CHECK(t.mixed(0, 5).empty() && t.mixed(6, 11).empty());
    CharStyle a, b;
    b.color = {1, 0, 0};
    b.styles = CharStyle::Underline;
    const CharPatch p = CharPatch::between(a, b);
    t.restyle([&p](CharStyle& c) { p.apply(c); });
    CHECK(t.color[0] == 1 && t.has(CharStyle::FauxBold) && t.has(CharStyle::Underline) && t.styleAt(7).size == 24 && t.styleAt(7).has(CharStyle::Underline));
    // Fichier : les plages reviennent (version 7) ; un texte d'un seul style garde la version 6, lue par les versions d'avant
    t.restyle(6, 8, [](CharStyle& c) {
        c.family = "Inter";
        c.style = "Bold";
        c.tracking = -50;
        c.kerning = CharStyle::Kerning::Zero;
        c.kern = 120;
        c.leading = 33;
        c.baselineShift = -2;
        c.stylisticSets = 4;
        c.charStyle = "Titre";
    });
    std::vector<uint8_t> bytes = encodeText(t);
    CHECK(bytes[0] == 7 && decodeText(bytes.data(), bytes.size()) == t);
    for (size_t cut = 1; cut < bytes.size(); cut += 7) CHECK(!decodeText(bytes.data(), bytes.size() - cut));
    TextContent plain;
    plain.text = "Hello";
    bytes = encodeText(plain);
    CHECK(bytes[0] == 6 && decodeText(bytes.data(), bytes.size()) == plain);
    // Styles de caractères : par plage
    Document doc(20, 20);
    doc.addLayer("Texte");
    doc.layer(0).text = std::make_shared<const TextContent>(u);
    TextContent red;
    red.color = {1, 0, 0};
    red.size = 40;
    CHECK(createTextStyle(doc, false, "Rouge", red));
    doc.layer(0).text = std::make_shared<const TextContent>(withCharacterStyle(doc.textStyles, u, "Rouge", 0, 5));
    CHECK(doc.layer(0).text->charStyle == "Rouge" && doc.layer(0).text->styleAt(7).charStyle.empty() && doc.layer(0).text->styleAt(7).size == 24);
    red.size = 50;
    CHECK(redefineTextStyle(doc, false, "Rouge", red));
    CHECK(doc.layer(0).text->size == 50 && doc.layer(0).text->styleAt(7).size == 24);
    // Dupliquer : la copie juste après sa source, avec ses réglages ; un nom pris est numéroté
    CHECK(createTextStyle(doc, false, "Bleu", red) && createTextStyle(doc, false, "Vert", red));
    CHECK(duplicateTextStyle(doc, false, "Bleu", "Bleu copie") == "Bleu copie");
    CHECK(doc.textStyles.character[2].name == "Bleu copie" && doc.textStyles.character[2].settings.size == 50);
    CHECK(duplicateTextStyle(doc, false, "Bleu", "Bleu copie") == "Bleu copie 1");
    CHECK(duplicateTextStyle(doc, false, "Inconnu", "x").empty());
    CHECK(deleteTextStyle(doc, false, "Rouge") && doc.layer(0).text->charStyle.empty() && doc.layer(0).text->size == 50);
}

static void testObjectSelection()
{
    // Un disque rouge de rayon 30 sur un fond gris légèrement bruité, image de 200 × 200
    const int W = 200, H = 200;
    std::vector<std::array<float, 4>> image(static_cast<size_t>(W) * H);
    uint32_t seed = 7;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            seed = seed * 1664525u + 1013904223u;
            const float noise = static_cast<float>((seed >> 24) % 9) / 255.f;
            const bool in = (x - 100) * (x - 100) + (y - 90) * (y - 90) < 30 * 30;
            image[static_cast<size_t>(y) * W + x] = in ? std::array<float, 4>{0.85f + noise, 0.1f + noise, 0.1f, 1} : std::array<float, 4>{0.45f + noise, 0.47f + noise, 0.5f, 1};
        }
    const QuickSampler sampler = [&](Rect r, std::vector<std::array<float, 4>>& out) {
        out.assign(static_cast<size_t>(r.w) * r.h, {0, 0, 0, 0});
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                if (r.x + x >= 0 && r.y + y >= 0 && r.x + x < W && r.y + y < H)
                    out[static_cast<size_t>(y) * r.w + x] = image[static_cast<size_t>(r.y + y) * W + r.x + x];
    };
    const auto area = [](const QuickRegion& q) {
        double a = 0;
        for (uint8_t v : q.coverage) a += v / 255.0;
        return a;
    };
    const auto at = [](const QuickRegion& q, int x, int y) { return q.bounds.contains(x, y) ? q.coverage[static_cast<size_t>(y - q.bounds.y) * q.bounds.w + x - q.bounds.x] : 0; };
    const double disc = std::numbers::pi * 900;
    // Rectangle autour du disque : le disque, pas le fond
    const auto r = objectSelect(sampler, W, H, {55, 45, 90, 90});
    CHECK(r && std::abs(area(*r) - disc) < disc * 0.08);
    CHECK(r && at(*r, 100, 90) == 255 && at(*r, 60, 50) == 0 && at(*r, 100, 140) == 0);
    // Clic sur le disque : le même objet ; sur le fond : rien
    const auto c = objectAt(sampler, W, H, 100, 90);
    CHECK(c && std::abs(area(*c) - disc) < disc * 0.08);
    CHECK(!objectAt(sampler, W, H, 10, 10));
    // Sujet : le disque, objet saillant de l'image
    const auto subject = selectSubject(sampler, W, H);
    CHECK(subject && std::abs(area(*subject) - disc) < disc * 0.1);
    CHECK(subject && at(*subject, 100, 90) == 255 && at(*subject, 10, 10) == 0);
    // Modèle de couleurs : un rouge est plus probable pour le mélange du rouge
    std::vector<std::array<float, 3>> reds(200, {0.85f, 0.1f, 0.1f}), greys(200, {0.45f, 0.47f, 0.5f});
    for (size_t i = 0; i < 200; ++i) reds[i][0] += static_cast<float>(i % 7) / 255.f, greys[i][1] += static_cast<float>(i % 5) / 255.f;
    const auto gr = Gmm::fit(reds, 5), gg = Gmm::fit(greys, 5);
    CHECK(gr && gg && gr->negLog({0.86f, 0.1f, 0.1f}) < gg->negLog({0.86f, 0.1f, 0.1f}));
}

// Générateur des tests de PhotoCraft (segment.rs, Rng)
struct PcRng {
    uint64_t s;
    explicit PcRng(uint64_t seed) : s((seed * 0x9E3779B97F4A7C15ull) | 1) {}
    float f32()
    {
        s ^= s << 13;
        s ^= s >> 7;
        s ^= s << 17;
        return static_cast<float>(s >> 40) / static_cast<float>(1 << 24);
    }
    float normal()
    {
        const float u = std::max(f32(), 1e-7f), v = f32();
        return std::sqrt(-2 * std::log(u)) * std::cos(2 * std::numbers::pi_v<float> * v);
    }
};

// « Choisir un objet » du Pinceau de réglage (PhotoCraft, choose_object_regions_tests.rs)
static void testChooseObject()
{
    const int W = 800, H = 600;
    using Px = std::array<float, 4>;
    const Px grey{220 / 255.f, 220 / 255.f, 215 / 255.f, 1}, blue{0.12f, 0.16f, 0.47f, 1};
    std::vector<Px> image(static_cast<size_t>(W) * H, grey);
    const QuickSampler sampler = [&](Rect r, std::vector<Px>& out) {
        out.assign(static_cast<size_t>(r.w) * r.h, {0, 0, 0, 0});
        for (int y = 0; y < r.h; ++y)
            for (int x = 0; x < r.w; ++x)
                if (r.x + x >= 0 && r.y + y >= 0 && r.x + x < W && r.y + y < H) out[static_cast<size_t>(y) * r.w + x] = image[static_cast<size_t>(r.y + y) * W + r.x + x];
    };
    const auto on = [](const std::optional<QuickRegion>& q, int x, int y) {
        return q && q->bounds.contains(x, y) && q->coverage[static_cast<size_t>(y - q->bounds.y) * q->bounds.w + x - q->bounds.x] >= 128;
    };
    const auto choose = [&](float x, float y) { return chooseObjectAt(sampler, W, H, x, y); };
    const auto plain = [&](float x, float y) { return objectAt(sampler, W, H, x, y); };
    const auto same = [](const std::optional<QuickRegion>& a, const std::optional<QuickRegion>& b) { return a && b && a->bounds == b->bounds && a->coverage == b->coverage; };
    // Une image unie est un objet : tout le document
    CHECK(!plain(400.5f, 300.5f));
    const auto flat = choose(400.5f, 300.5f);
    CHECK(flat && flat->bounds == (Rect{0, 0, W, H}) && std::all_of(flat->coverage.begin(), flat->coverage.end(), [](uint8_t v) { return v == 255; }));
    image[437 * W + 601] = {grey[0] - 0.15f, grey[1] - 0.15f, grey[2] - 0.15f, 1}; // un point suffit
    CHECK(!on(choose(100.5f, 100.5f), 700, 100));

    PcRng rng(20044);
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const float dx = static_cast<float>(x) + 0.5f - 250, dy = static_cast<float>(y) + 0.5f - 300;
            const auto in = [&](int x0, int y0, int x1, int y1) { return x >= x0 && x < x1 && y >= y0 && y < y1; };
            Px& p = image[static_cast<size_t>(y) * W + x];
            p = grey;
            if (y >= 480) {
                const float n = rng.normal() * 0.16f;
                for (size_t c = 0; c < 3; ++c) p[c] = std::clamp(p[c] + n, 0.f, 1.f);
            } else if (in(220, 260, 300, 340)) p = {0.94f, 0.82f, 0.12f, 1};
            else if (dx * dx + dy * dy <= 120 * 120) p = blue;
            else if (in(650, 350, 750, 450)) p = {1, 0, 0, 1};
            else if (in(500, 200, 700, 400)) p = {1, 0.647f, 0, 1};
        }
    const auto disc = [&](const std::optional<QuickRegion>& q) {
        for (const auto& [x, y] : {std::pair{260, 300}, {225, 265}, {295, 335}, {160, 300}, {250, 190}, {250, 410}, {360, 300}}) CHECK(on(q, x, y));
        for (const auto& [x, y] : {std::pair{50, 50}, {135, 185}, {450, 300}, {250, 440}}) CHECK(!on(q, x, y));
    };
    // Le carré posé dans le disque en fait partie ; la Sélection d'objet les garde séparés
    CHECK(!on(plain(260.5f, 300.5f), 160, 300) && !on(plain(160.5f, 300.5f), 260, 300));
    disc(choose(260.5f, 300.5f));
    disc(choose(160.5f, 300.5f));
    // Deux carrés qui se chevauchent restent deux objets
    CHECK(same(choose(720.5f, 430.5f), plain(720.5f, 430.5f)) && same(choose(550.5f, 250.5f), plain(550.5f, 250.5f)));
    // La bande de bruit est un objet ; le fond lisse n'en est pas un
    CHECK(!plain(400.5f, 540.5f));
    const auto strip = choose(400.5f, 540.5f);
    CHECK(on(strip, 400, 540) && on(strip, 10, 500) && on(strip, 790, 590) && on(strip, 400, 490) && !on(strip, 400, 440) && !on(strip, 50, 50));
    for (const auto& [x, y] : {std::pair{50.5f, 50.5f}, {450.5f, 150.5f}, {362.5f, 362.5f}, {112.5f, 362.5f}, {600.5f, 460.5f}, {-5.f, 50.f}}) CHECK(!choose(x, y));

    // En gris, le carré orange se distingue à peine du fond : trouvé quand même
    for (Px& p : image) p[0] = p[1] = p[2] = 0.299f * p[0] + 0.587f * p[1] + 0.114f * p[2];
    disc(choose(260.5f, 300.5f));
    CHECK(!plain(550.5f, 250.5f));
    const auto orange = choose(550.5f, 250.5f);
    CHECK(on(orange, 510, 390) && on(orange, 690, 210) && !on(orange, 680, 380) && !on(orange, 490, 300) && !on(orange, 600, 190));
    for (const auto& [x, y] : {std::pair{50.5f, 440.5f}, {450.5f, 380.5f}, {600.5f, 460.5f}}) CHECK(!choose(x, y));
    // Un dégradé ne donne toujours rien
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) image[static_cast<size_t>(y) * W + x] = {0.1f + 0.8f * static_cast<float>(x) / W, 0.4f, 0.5f, 1};
    CHECK(!choose(400.5f, 300.5f) && !choose(100.5f, 500.5f));
    // Un anneau autour du fond, ou transparent au milieu, reste un anneau
    for (const bool hole : {false, true}) {
        for (int y = 0; y < H; ++y)
            for (int x = 0; x < W; ++x) {
                const float dx = static_cast<float>(x) + 0.5f - 400, dy = static_cast<float>(y) + 0.5f - 300, r2 = dx * dx + dy * dy;
                image[static_cast<size_t>(y) * W + x] = r2 < 60 * 60 ? (hole ? Px{0, 0, 0, 0} : grey) : r2 <= 140 * 140 ? blue : grey;
            }
        const auto ring = choose(300.5f, 300.5f);
        CHECK(on(ring, 300, 300) && !on(ring, 400, 300));
        if (hole) CHECK(!choose(400.5f, 300.5f));
        else CHECK(same(ring, plain(300.5f, 300.5f)));
    }
}

// Sujet : la netteté départage des couleurs semblables (PhotoCraft, segment/tests.rs)
static void testSubjectSharpness()
{
    const int w = 160, h = 120;
    const auto blur7 = [&](const std::vector<float>& v) {
        std::vector<float> out(v.size());
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                double s = 0;
                int n = 0;
                for (int yy = std::max(0, y - 7); yy <= std::min(h - 1, y + 7); ++yy)
                    for (int xx = std::max(0, x - 7); xx <= std::min(w - 1, x + 7); ++xx) s += v[static_cast<size_t>(yy) * w + xx], ++n;
                out[static_cast<size_t>(y) * w + x] = static_cast<float>(s / n);
            }
        return out;
    };
    std::vector<std::array<float, 3>> px(static_cast<size_t>(w) * h);
    std::vector<bool> truth(px.size());
    const auto means = [&] {
        const std::vector<float> s = subjectSaliency(px, w, h);
        double fg = 0, bg = 0, n = 0;
        for (size_t i = 0; i < s.size(); ++i) (truth[i] ? fg : bg) += s[i], n += truth[i];
        return std::pair(fg / n, bg / (static_cast<double>(s.size()) - n));
    };
    // Un disque net et texturé sur un fond flou de même couleur moyenne
    PcRng rng(17);
    std::array<std::vector<float>, 3> b;
    float top = 1e-6f;
    for (auto& v : b) {
        v.resize(px.size());
        for (float& x : v) x = rng.f32() - 0.5f;
        v = blur7(blur7(v));
        for (float x : v) top = std::max(top, std::abs(x));
    }
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float dx = static_cast<float>(x) + 0.5f - 95, dy = static_cast<float>(y) + 0.5f - 62;
            truth[i] = dx * dx + dy * dy <= 900;
            const float tex = truth[i] ? 0.2f * (rng.f32() - 0.5f) : 0;
            const std::array<float, 3> base{0.45f, 0.5f, 0.4f};
            for (size_t c = 0; c < 3; ++c) px[i][c] = std::clamp(base[c] + 0.45f / top * b[c][i] + tex, 0.f, 1.f);
        }
    auto [fg, bg] = means();
    CHECK(fg > 0.7 && bg < 0.3);
    // Un sujet lisse sur un fond net : la netteté ne tire pas vers le fond
    PcRng r5(5);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const size_t i = static_cast<size_t>(y) * w + x;
            const float dx = static_cast<float>(x) + 0.5f - 80, dy = static_cast<float>(y) + 0.5f - 60;
            truth[i] = dx * dx + dy * dy <= 45 * 45;
            px[i] = {0.62f, 0.5f, 0.4f};
            if (!truth[i])
                for (size_t c = 0; c < 3; ++c) px[i][c] = std::array{0.45f, 0.5f, 0.4f}[c] + 0.3f * (r5.f32() - 0.5f);
        }
    std::tie(fg, bg) = means();
    CHECK(fg > bg + 0.3);
    // Seul un partage franc compte
    PcRng r3(3);
    std::vector<float> even(8000), ring(8000), split(8000);
    for (float& v : even) v = 0.4f + 0.2f * r3.f32();
    for (int i = 0; i < 8000; ++i) {
        ring[static_cast<size_t>(i)] = std::abs(std::hypot(i % 100 - 50, i / 100 - 40) - 20) < 1.5 ? 1 : 0;
        split[static_cast<size_t>(i)] = i % 100 < 25 ? 0.8f + 0.2f * r3.f32() : 0.1f * r3.f32();
    }
    CHECK(focusSplit({}) == 0 && focusSplit(std::vector<float>(8000, 0.7f)) == 0 && focusSplit(even) == 0 && focusSplit(ring) == 0);
    CHECK(focusSplit(split) > 0.9f);
}

static void testSlices()
{
    // Une tranche au milieu : quatre tranches automatiques autour, numérotées de haut en bas, de gauche à droite
    const Rect canvas{0, 0, 100, 100};
    const std::vector<Rect> autos = autoSlices(canvas, {{20, 20, 30, 30}});
    CHECK(autos.size() == 4);
    long area = 0;
    for (const Rect& r : autos) area += static_cast<long>(r.w) * r.h;
    CHECK(area == 10000 - 900);
    Slice user;
    user.id = 1;
    user.rect = {20, 20, 30, 30};
    std::vector<ResolvedSlice> all = resolveSlices(canvas, {user}, "image");
    CHECK(all.size() == 5);
    CHECK(all[2].id == 1u && all[2].number == 3 && all[2].name == "image_03");
    CHECK(!all[0].id && all[0].rect == (Rect{0, 0, 100, 20}) && all[0].name == "image_01");
    // Sans tranche : une seule, au nom du document
    all = resolveSlices(canvas, {}, "image");
    CHECK(all.size() == 1 && all[0].name == "image");
    // Deux tranches qui se chevauchent : la dernière au-dessus ; la première a deux morceaux, le second nommé -NN
    Slice a = user, b = user;
    a.name = "haut";
    a.rect = {0, 0, 100, 40};
    b.id = 2;
    b.rect = {40, 0, 20, 100};
    all = resolveSlices(canvas, {a, b}, "image");
    int pieces = 0;
    for (const ResolvedSlice& r : all)
        if (r.id == 1u) ++pieces;
    CHECK(pieces == 2);
    CHECK(all[0].name == "haut" && all[2].name == "haut-03");
    // Les tranches suivent la taille de l'image et se relisent
    Document d(100, 100);
    d.addLayer("Calque");
    d.slices = {user};
    resizeDocument(d, 200, 200, Resample::Bilinear);
    CHECK(d.slices[0].rect == (Rect{40, 40, 60, 60}));
    d.slices[0].url = "https://exemple.fr";
    const std::vector<uint8_t> file = encodeDocument(d);
    Document e(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), e, error) && e.slices == d.slices);
}

static void testAlign()
{
    // Trois carrés de 10 px : aux x 0, 30 et 80
    Document d(200, 100);
    const auto square = [&](int x, int y) {
        d.addLayer("Carré");
        std::vector<uint8_t> px(10 * 10 * 4, 255);
        d.layer(d.layerCount() - 1).pixels.writeRect({x, y, 10, 10}, px.data(), 40);
        return d.layerCount() - 1;
    };
    const int a = square(0, 0), b = square(30, 20), c = square(80, 50);
    // Bords supérieurs : sur le plus haut ; bords droits : sur le plus à droite
    CHECK(alignLayers(d, {a, b, c}, AlignEdge::Top).moved == 2);
    CHECK(contentBounds(d.layer(c)).y == 0);
    CHECK(alignLayers(d, {a, b}, AlignEdge::Right).ok && contentBounds(d.layer(a)).x == 30);
    // Un seul calque, sans sélection : sur la zone de travail (centre : 95)
    CHECK(alignLayers(d, {c}, AlignEdge::HCenter).ok && contentBounds(d.layer(c)).x == 95);
    // Répartir les bords gauches de x 30, 30, 95 : 30, 62 (arrondi), 95
    const int x0 = 0;
    (void)x0;
    d.moveLayerBy(a, -30, 0); // a revient en 0
    CHECK(distributeLayers(d, {a, b, c}, 3).ok);
    CHECK(contentBounds(d.layer(b)).x == 48 || contentBounds(d.layer(b)).x == 47);
    // Horizontalement : espaces égaux (largeurs 10, étendue 0 à 105 : espaces de 37,5)
    CHECK(distributeLayers(d, {a, b, c}, 6).ok);
    CHECK(contentBounds(d.layer(b)).x == 48 || contentBounds(d.layer(b)).x == 47);
    // Sur la sélection : bords supérieurs à y 40
    d.setSelection(Mask::rect(200, 100, {0, 40, 200, 20}));
    CHECK(alignLayers(d, {a}, AlignEdge::Top).ok && contentBounds(d.layer(a)).y == 40);
    d.setSelection(Mask());
    // Position verrouillée : refus, rien ne bouge
    d.layer(b).locks = LockPosition;
    const AlignResult r = alignLayers(d, {a, b}, AlignEdge::Left);
    CHECK(!r.ok && !r.error.empty() && contentBounds(d.layer(a)).x == 0);
    // Moins de trois calques : pas de répartition
    CHECK(!distributeLayers(d, {a, c}, 0).ok);
}

// Panneau Couches d'un document CMJN, Lab ou gris : valeurs, affichage, peinture dans une couche, diviser et fusionner.
// Les valeurs de Diviser et de Fusionner la couche de ton direct ont été comparées à PhotoCraft.
static void testChannelsByMode()
{
    const auto make = [](ColorMode mode, SampleType sample) {
        FlatImage f;
        f.allocate(70, 9, {mode, sample});
        for (size_t i = 0; i < f.pixels(); ++i) {
            for (int c = 0; c < f.format.colors(); ++c) writeSample(f.at(i), sample, c, 0.1f + 0.15f * static_cast<float>(c) + static_cast<float>(i % 40) / 200.f);
            writeSample(f.at(i), sample, f.format.colors(), 1.f);
        }
        return documentFromFlat(f, "Fond", "Calque");
    };
    Document d = make(ColorMode::Cmyk, SampleType::U16);
    CHECK(panelColors(d) == 4 && alphaBase(d) == 4 && hasComposite(d) && allColorsShown(d) && viewIsPlain(d));
    CHECK(panelColors(make(ColorMode::Lab, SampleType::U8)) == 3 && panelColors(make(ColorMode::Grayscale, SampleType::U8)) == 0);
    std::vector<float> ink(5), tones(4);
    readNative(d.layer(0).pixels, d.color, {7, 3, 1, 1}, ink.data());
    channelTones(d, {7, 3, 1, 1}, tones.data());
    for (size_t k = 0; k < 4; ++k) CHECK(std::abs(tones[k] - (1 - ink[k])) < 1e-6f);
    // Le noir seul : son ton en gris ; sans le noir : l'image des trois autres encres
    uint8_t px[4];
    d.colorShown = {false, false, false, true};
    compositeView(d, {7, 3, 1, 1}, px, 4);
    CHECK(px[0] == std::lround(tones[3] * 255) && px[1] == px[0] && px[3] == 255);
    d.colorShown = {true, true, true, false};
    compositeView(d, {7, 3, 1, 1}, px, 4);
    float three[5] = {ink[0], ink[1], ink[2], 0, 1};
    const Rgba8 want = proxyPixel(d.color, three);
    CHECK(std::abs(px[0] - want.r) <= 1 && std::abs(px[2] - want.b) <= 1);
    d.colorShown.fill(true);
    const Mask black = selectionFromColorChannel(d, 3);
    CHECK(black.at(7, 3) == std::lround(tones[3] * 255));

    // Peinture dans le noir seulement : les autres encres gardent leurs valeurs exactes
    const Layer before = d.layer(0);
    d.layer(0).pixels.fillRect({0, 0, 20, 5}, {0, 0, 0, 255});
    settle(d.layer(0).pixels, &before.pixels, d.color);
    std::vector<float> painted(5), kept(5);
    readNative(d.layer(0).pixels, d.color, {7, 3, 1, 1}, painted.data());
    CHECK(!keepChannels(d.layer(0), before, 8, d.color).empty());
    readNative(d.layer(0).pixels, d.color, {7, 3, 1, 1}, kept.data());
    CHECK(kept[0] == ink[0] && kept[1] == ink[1] && kept[2] == ink[2] && kept[3] == painted[3] && kept[3] != ink[3]);

    // Diviser puis fusionner rend les mêmes pixels, à la même profondeur
    for (const ColorMode mode : {ColorMode::Rgb, ColorMode::Cmyk, ColorMode::Lab})
        for (const SampleType sample : {SampleType::U8, SampleType::U16}) {
            Document doc = make(mode, sample);
            doc.resolution = 300;
            AlphaChannel a;
            a.name = "Alpha 1";
            a.plane = channelFromSelection(Mask::rect(70, 9, {10, 2, 20, 5}));
            doc.channels.push_back(a);
            CHECK(canSplit(doc));
            const std::vector<Document> parts = splitChannels(doc, "Fond");
            CHECK(parts.size() == static_cast<size_t>(colorChannels(mode)) + 1 && parts[0].color.format == (PixelFormat{ColorMode::Grayscale, sample}) && parts[0].resolution == 300);
            std::vector<const Document*> sources;
            for (const Document& p : parts) sources.push_back(&p);
            const std::optional<Document> back = mergeChannels(sources, mode, "Fond", "Alpha");
            CHECK(back && back->color.format == doc.color.format && flatFromDocument(*back).px == flatFromDocument(doc).px);
            CHECK(back && back->channels.size() == 1 && back->channels[0].name == "Alpha 1" && back->channels[0].plane.value(15, 4) == 255 && back->channels[0].plane.value(5, 4) == 0);
        }
    Document gray = make(ColorMode::Grayscale, SampleType::U8);
    CHECK(!canSplit(gray) && !mergeChannels({&gray, &gray}, ColorMode::Rgb, "Fond", "Alpha"));
    Document two = make(ColorMode::Rgb, SampleType::U8);
    two.addLayer("Calque 1");
    CHECK(!canSplit(two) && splitChannels(two, "Fond").empty());

    // Encre à 40 % de densité sur la moitié gauche : c + (d·encre + (1 − d)·c·encre − c)
    Document spot = make(ColorMode::Rgb, SampleType::U8);
    AlphaChannel s;
    s.spot = true;
    s.color = {0x30 / 255.f, 0x80 / 255.f, 0xc0 / 255.f};
    s.opacity = 0.4f;
    s.plane = channelFromSelection(Mask::rect(70, 9, {0, 0, 35, 9}));
    spot.channels.push_back(s);
    const Rgba8 was = spot.layer(0).pixelAt(3, 3), right = spot.layer(0).pixelAt(60, 3);
    CHECK(!mergeSpotChannel(gray, 0, "Fond") && mergeSpotChannel(spot, 0, "Fond"));
    const Rgba8 now = spot.layer(0).pixelAt(3, 3);
    const float c = was.b / 255.f, over = 0.4f * s.color[2] + 0.6f * c * s.color[2];
    CHECK(spot.channels.empty() && std::abs(now.b - over * 255) < 0.6f && spot.layer(0).pixelAt(60, 3) == right && spot.layer(0).background);
}

static void testChannels()
{
    // Couche alpha d'après une sélection, puis sélection d'après la couche
    Document d(40, 30);
    d.addLayer("Calque 1");
    std::vector<uint8_t> px(40 * 30 * 4);
    for (size_t k = 0; k < px.size(); k += 4) px[k] = 200, px[k + 1] = 100, px[k + 2] = 50, px[k + 3] = 255;
    d.layer(0).pixels.writeRect({0, 0, 40, 30}, px.data(), 40 * 4);
    AlphaChannel ch;
    ch.name = "Alpha 1";
    ch.plane = channelFromSelection(Mask::rect(40, 30, {10, 5, 20, 10}));
    d.channels.push_back(ch);
    const Mask back = selectionFromChannel(d.channels[0], 40, 30);
    CHECK(back.at(15, 10) == 255 && back.at(2, 2) == 0);
    // Affichage : l'image telle quelle tant que tout est montré
    CHECK(viewIsPlain(d));
    std::vector<uint8_t> out(40 * 30 * 4);
    // Rouge seul : ses valeurs en gris
    d.colorShown = {true, false, false};
    CHECK(!viewIsPlain(d));
    compositeView(d, d.bounds(), out.data(), 40 * 4);
    CHECK(out[0] == 200 && out[1] == 200 && out[2] == 200 && out[3] == 255);
    // Rouge et vert : l'image sans le bleu
    d.colorShown = {true, true, false};
    compositeView(d, d.bounds(), out.data(), 40 * 4);
    CHECK(out[0] == 200 && out[1] == 100 && out[2] == 0);
    // La couche seule : son gris
    d.colorShown = {false, false, false};
    d.channels[0].visible = true;
    compositeView(d, d.bounds(), out.data(), 40 * 4);
    CHECK(out[0] == 0 && out[(10 * 40 + 15) * 4] == 255);
    // Avec l'image : surimpression rouge à 50 % sur les zones masquées, rien sur la zone sélectionnée
    d.colorShown = {true, true, true};
    compositeView(d, d.bounds(), out.data(), 40 * 4);
    CHECK(out[0] == 228 && out[1] == 50 && out[2] == 25);
    CHECK(out[(10 * 40 + 15) * 4] == 200 && out[(10 * 40 + 15) * 4 + 1] == 100);
    // « Zones sélectionnées » : l'inverse
    d.channels[0].selectedAreas = true;
    compositeView(d, d.bounds(), out.data(), 40 * 4);
    CHECK(out[0] == 200 && out[(10 * 40 + 15) * 4 + 1] == 50);
    // Enregistrement natif et historique
    d.channels[0].color = {0, 0, 1};
    d.channels[0].opacity = 0.7f;
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document e(1, 1);
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), e, error));
    CHECK(e.channels.size() == 1 && e.channels[0].name == "Alpha 1" && e.channels[0].selectedAreas && e.channels[0].visible);
    CHECK(std::abs(e.channels[0].opacity - 0.7f) < 0.01f && e.channels[0].color[2] == 1.f);
    CHECK(selectionFromChannel(e.channels[0], 40, 30).at(15, 10) == 255 && selectionFromChannel(e.channels[0], 40, 30).at(35, 25) == 0);
    History h;
    h.reset(d, "Ouvrir");
    d.channels.clear();
    h.push(d, "Supprimer la couche");
    CHECK(h.undo(d) && d.channels.size() == 1);
}

static void testPatternPhase()
{
    Effect e = defaultEffect(FxKind::PatternOverlay);
    LayerStyle st{true, {defaultEffect(FxKind::DropShadow), e}};
    const std::vector<uint8_t> plain = encodeStyle(st);
    st.items[1].phaseX = 105, st.items[1].phaseY = -7.5f;
    const std::vector<uint8_t> moved = encodeStyle(st);
    CHECK(moved.size() == plain.size() + 16); // sans décalage, le bloc est celui d'avant
    const auto back = decodeStyle(moved.data(), moved.size());
    CHECK(back && back->items.size() == 2);
    CHECK(back->items[1].phaseX == 105.f);
    CHECK(back->items[1].phaseY == -7.5f);
    st.items[1].patternAngle = -45;
    const std::vector<uint8_t> turned = encodeStyle(st);
    const auto angled = decodeStyle(turned.data(), turned.size());
    CHECK(angled && angled->items[1].patternAngle == -45.f && angled->items[1].phaseX == 105.f && angled->items[0].patternAngle == 0.f);
    const auto old = decodeStyle(plain.data(), plain.size()); // ancien fichier
    CHECK(old && old->items.size() == 2 && old->items[1].phaseX == 0);
}

// Incrustation de motif non liée et droite (PhotoCraft #14961, rangées mesurées sur Photoshop) : à 200 %, un seul pixel
// mélangé à chaque bord du carreau ; une phase d'un demi-pixel est arrondie au pixel
static void testPatternOverlaySampling()
{
    Pattern q;
    q.name = "Quadrants";
    q.width = q.height = 20;
    q.rgba.resize(20 * 20 * 4);
    for (int y = 0; y < 20; ++y)
        for (int x = 0; x < 20; ++x) {
            const Rgba8 c = x == 0 && y == 0 ? Rgba8{255, 255, 255, 255} : y < 10 ? (x < 10 ? Rgba8{255, 0, 0, 255} : Rgba8{0, 255, 0, 255})
                                                                             : (x < 10 ? Rgba8{0, 0, 255, 255} : Rgba8{0, 0, 0, 255});
            std::memcpy(&q.rgba[static_cast<size_t>(y * 20 + x) * 4], &c, 4);
        }
    const auto row = [&](float scale, float phaseX) {
        Document d(400, 300);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("forme");
        d.layer(1).pixels.fillRect({100, 75, 200, 150}, {255, 128, 0, 255});
        Effect e = defaultEffect(FxKind::PatternOverlay);
        e.pattern = q;
        e.link = false;
        e.patternScale = scale;
        e.phaseX = phaseX;
        d.layer(1).style = std::make_shared<const LayerStyle>(LayerStyle{true, {e}});
        std::vector<uint8_t> px(41 * 4);
        d.composite({100, 150, 41, 1}, px.data(), 41 * 4);
        return px;
    };
    const auto check = [](const std::vector<uint8_t>& px, std::vector<std::pair<int, std::array<int, 3>>> runs) {
        int x = 0;
        bool ok = true;
        for (const auto& [n, c] : runs)
            for (int k = 0; k < n; ++k, ++x)
                for (int ch = 0; ch < 3; ++ch) ok = ok && std::abs(px[static_cast<size_t>(x) * 4 + static_cast<size_t>(ch)] - c[static_cast<size_t>(ch)]) <= 2;
        CHECK(ok);
    };
    const std::array<int, 3> K{0, 0, 0}, B{0, 0, 255}, KB{0, 0, 128};
    check(row(2, 0), {{19, K}, {1, KB}, {19, B}, {1, KB}, {1, K}});
    check(row(2, 10), {{9, B}, {1, KB}, {19, K}, {1, KB}, {11, B}});
    check(row(1, 25.5f), {{6, K}, {10, B}, {10, K}, {5, B}});
}

static void testStylePresets()
{
    const std::vector<StyleGroup> groups = builtinStyles();
    CHECK(groups.size() == 3);
    CHECK(groups[0].items[0].style.items.empty()); // Style par défaut (aucun)
    // Ordre de la liste de Photoshop : Chrome a son biseau avant son contour et son incrustation en dégradé
    const StylePreset& chrome = groups[1].items[2];
    CHECK(chrome.name == "Chrome");
    CHECK(chrome.style.items[0].kind == FxKind::BevelEmboss && chrome.style.items[1].kind == FxKind::Stroke);
    // Appliquer remplace ; Maj (add) ajoute ; « Évidé » met le fond à 0
    Layer l;
    l.fillOpacity = 100;
    applyStylePreset(l, groups[0].items[1], false);
    CHECK(l.style && l.style->items.size() == 1 && l.fillOpacity == 255);
    applyStylePreset(l, groups[0].items[3], true);
    CHECK(l.style->items.size() == 2);
    applyStylePreset(l, groups[1].items[6], false);
    CHECK(l.style->items.size() == 1 && l.fillOpacity == 0);
    applyStylePreset(l, groups[0].items[0], false);
    CHECK(!l.style && l.fillOpacity == 255);
    // Enregistrement d'un style de l'utilisateur
    StylePreset mine = chrome;
    mine.name = "Mon style";
    mine.blend = BlendMode::Multiply;
    mine.fill = 77;
    const std::vector<uint8_t> bytes = encodeStylePreset(mine);
    const auto back = decodeStylePreset(bytes.data(), bytes.size());
    CHECK(back && back->name == "Mon style" && back->blend == BlendMode::Multiply && back->fill == 77 && !back->opacity);
    CHECK(back->style.items.size() == chrome.style.items.size());
    CHECK(!decodeStylePreset(bytes.data(), 5));
}

// Bibliothèques de styles (.asl), d'après les tests de PhotoCraft (craft-psd asl.rs, photocraft-io asl_map.rs)
// Fichiers de dégradés (.grd), tests traduits de craft-psd (grd.rs) et de l'import de PhotoCraft
static void testGrd()
{
    using namespace img::grd;
    using M = Color::Model;
    auto sample = [] {
        Gradient sunset{"Sunset ✓", false,
                        {{0.0f, 0.5f, {M::Foreground, {}}}, {0.25f, 0.3f, {M::Rgb, {1.0f, 0.5f, 0.0f, 0}}}, {1.0f, 0.5f, {M::Background, {}}}},
                        {{0.0f, 1.0f, 0.5f}, {1.0f, 0.25f, 0.5f}}};
        Gradient noise{"Noise", true, {}, {{0.0f, 1.0f, 0.5f}, {1.0f, 1.0f, 0.5f}}};
        return std::vector<Gradient>{sunset, noise};
    };
    // Aller-retour, y compris hors RVB
    CHECK(parse(write(sample())) == sample());
    {
        std::vector<Color> colors{{M::Foreground, {}}, {M::Hsb, {217.5f, 0.75f, 0.5f, 0}}, {M::Cmyk, {0.125f, 0.25f, 0.75f, 0.5f}},
                                  {M::Lab, {61.0f, -18.25f, 45.75f, 0}}, {M::Gray, {0.625f, 0, 0, 0}}, {M::Background, {}}};
        Gradient mixed{"Mixed color stops", false, {}, {{0.0f, 0.25f, 0.5f}, {1.0f, 0.875f, 0.75f}}};
        for (size_t i = 0; i < colors.size(); ++i) mixed.stops.push_back({static_cast<float>(i) / 8.0f, 0.75f, colors[i]});
        CHECK(parse(write({mixed})) == std::vector<Gradient>{mixed});
        Gradient blue = sample()[0];
        blue.stops[1].color = {M::Rgb, {0.70659995f, 0.7651291f, 0.93340003f, 0}};
        CHECK(parse(write({blue})) == std::vector<Gradient>{blue});
    }
    // Sans arrêts d'opacité, deux arrêts opaques sont écrits
    {
        Gradient implicit = sample()[0];
        implicit.opacity.clear();
        auto back = parse(write({implicit}));
        CHECK(back && (*back)[0].opacity == (std::vector<std::array<float, 3>>{{0.0f, 1.0f, 0.5f}, {1.0f, 1.0f, 0.5f}}));
    }
    // Fichiers hostiles
    {
        std::string why;
        CHECK(!parse({}, &why) && !why.empty());
        const uint8_t v3[] = {'8', 'B', 'G', 'R', 0, 3}, psd[] = {'8', 'B', 'P', 'S', 0, 5};
        CHECK(!parse(v3) && !parse(psd));
        const Bytes b = write(sample());
        for (size_t cut = 0; cut < b.size(); ++cut) (void)parseWithFolders(View(b).first(cut));
        for (size_t i = 0; i < b.size(); ++i) {
            Bytes c = b;
            c[i] ^= 0x5a;
            (void)parseWithFolders(c);
        }
        CHECK(!parse(write({})));
    }
    // Dossiers : la liste à plat reste lisible, les chemins reviennent
    {
        Gradient first = sample()[0], second = first;
        second.stops[1].color = {M::Rgb, {0.0f, 0.5f, 1.0f, 0}};
        const std::vector<Gradient> gradients{first, second, first};
        const std::vector<std::vector<std::string>> folders{{"Warm", "Clouds"}, {}, {"Cool"}};
        auto encoded = writeWithFolders(gradients, folders);
        CHECK(encoded && parse(*encoded) == gradients);
        auto file = parseWithFolders(*encoded);
        CHECK(file && file->gradients == gradients && file->folders == folders);
        // La longueur rangée est celle du descripteur, sans alignement
        const std::string_view tag = "8BIMphry";
        auto at = std::search(encoded->begin(), encoded->end(), tag.begin(), tag.end());
        CHECK(at != encoded->end());
        const size_t pos = static_cast<size_t>(at - encoded->begin()) + tag.size();
        const size_t len = (size_t((*encoded)[pos]) << 24) | (size_t((*encoded)[pos + 1]) << 16) | (size_t((*encoded)[pos + 2]) << 8) | (*encoded)[pos + 3];
        CHECK(pos + 4 + len == encoded->size());
        // Section tronquée : erreur avec les dossiers, liste à plat intacte
        Bytes cut = *encoded;
        cut.pop_back();
        CHECK(!parseWithFolders(cut) && parse(cut) == gradients);
        // Noms de dossiers refusés, nombre de chemins faux
        for (const char* bad : {"", " Warm", "Warm\0"}) CHECK(!writeWithFolders(sample(), {{std::string(bad, std::strlen(bad) + (bad[0] == 'W'))}, {}}));
        CHECK(!writeWithFolders(sample(), {{"A"}}));
        auto flat = writeWithFolders(sample(), {});
        CHECK(flat && parseWithFolders(*flat)->folders.empty());
    }
    // Couleurs des préréglages
    {
        auto rgb = [](const Color& c) { return presetColor(c, 0).rgb; };
        auto near = [](std::array<float, 3> a, std::array<float, 3> b) {
            return std::abs(a[0] - b[0]) < 2e-3f && std::abs(a[1] - b[1]) < 2e-3f && std::abs(a[2] - b[2]) < 2e-3f;
        };
        CHECK(near(rgb({M::Hsb, {120, 1, 1, 0}}), {0, 1, 0}));
        CHECK(near(rgb({M::Cmyk, {0, 1, 0, 0.5f}}), {0.5f, 0, 0.5f}));
        CHECK(near(rgb({M::Gray, {0.25f, 0, 0, 0}}), {0.75f, 0.75f, 0.75f}));
        CHECK(near(rgb({M::Lab, {100, 0, 0, 0}}), {1, 1, 1}));
        CHECK(presetColor({M::Background, {}}, 0.5f).source == img::GradientPreset::Source::Background);
    }
    // Import : groupe du fichier, sous-groupes des dossiers, bruit sauté, noms uniques ; puis export et retour
    {
        Gradient a = sample()[0];
        a.name = "Rouge";
        Gradient b = a, c = a;
        c.stops[1].midpoint = 0.3f;
        std::vector<std::vector<std::string>> folders{{"Chauds"}, {"Chauds", "Vifs"}, {}, {}};
        auto bytes = writeWithFolders({a, b, c, sample()[1]}, folders);
        std::string why;
        auto imp = importGradients(*bytes, "Feu", {"Rouge"}, &why);
        CHECK(imp && imp->group.name == "Feu");
        CHECK(imp->names == (std::vector<std::string>{"Rouge 2", "Rouge 3", "Rouge 4"}));
        CHECK(imp->group.subgroups.size() == 1 && imp->group.subgroups[0].name == "Chauds" && imp->group.subgroups[0].items.size() == 2);
        CHECK(imp->group.subgroups[0].items[1].folder == std::vector<std::string>{"Vifs"});
        CHECK(imp->group.items.size() == 1 && !imp->group.items[0].colorMidpoints.empty());
        CHECK(imp->group.items[0].opacity.size() == 2 && imp->warnings.size() == 3);
        const auto& sub = imp->group.subgroups[0].items;
        auto out = exportGradients({{&sub[0], {"Feu", "Chauds"}}, {&sub[1], {"Feu", "Chauds"}}});
        auto back = parseWithFolders(*out);
        CHECK(back && back->folders == (std::vector<std::vector<std::string>>{{"Feu", "Chauds"}, {"Feu", "Chauds", "Vifs"}}));
        CHECK(back->gradients[0].stops[0].color.model == M::Foreground && back->gradients[0].stops[1].midpoint == 0.3f && back->gradients[0].stops[2].midpoint == 0.5f);
        // Bibliothèque entière : groupes, sous-groupes et dossiers reviennent
        std::vector<img::GradientGroup> lib = img::builtinGradients();
        lib.push_back(imp->group);
        auto saved = writeLibrary(lib);
        CHECK(saved);
        const auto reread = readLibrary(*saved);
        CHECK(reread.size() == lib.size() && reread.back().name == "Feu" && reread.back().subgroups.size() == 1);
        CHECK(reread.back().subgroups[0].items[1].folder == std::vector<std::string>{"Vifs"});
        CHECK(reread[0].items.size() == lib[0].items.size() && reread[0].items[0].colors[0].source == img::GradientPreset::Source::Foreground);
        CHECK(reread[0].items[1].opacity == lib[0].items[1].opacity);
        CHECK(!importGradients(write({sample()[1]}), "Bruit", {}));
        CHECK(!exportGradients({}));
    }
}

static void testAsl()
{
    using namespace img::psd;
    Pattern grid;
    grid.name = "Grille";
    grid.width = 4;
    grid.height = 3;
    for (int y = 0; y < 3; ++y)
        for (int x = 0; x < 4; ++x) grid.rgba.insert(grid.rgba.end(), {static_cast<uint8_t>(x * 60), static_cast<uint8_t>(y * 80), 128, 255});
    StylePreset gold;
    gold.name = "Or";
    for (FxKind k : {FxKind::DropShadow, FxKind::Stroke, FxKind::ColorOverlay}) gold.style.items.push_back(defaultEffect(k));
    gold.style.items[0].distance = 7;
    gold.style.items[1].size = 4;
    gold.style.items[1].position = StrokePosition::Inside;
    gold.style.items[2].blend = BlendMode::Multiply;
    gold.style.items[2].color = {1, 0.5f, 0};
    gold.blend = BlendMode::Screen;
    gold.opacity = 204;
    gold.fill = 64;
    StylePreset textured;
    textured.name = "Texturé";
    Effect bevel = defaultEffect(FxKind::BevelEmboss);
    bevel.texture = true;
    bevel.pattern = grid;
    bevel.patternScale = 0.5f;
    Effect overlay = defaultEffect(FxKind::PatternOverlay);
    overlay.pattern = grid;
    overlay.patternScale = 2;
    textured.style.items = {bevel, overlay};
    StylePreset off = gold;
    off.name = "or";
    off.blend.reset();
    off.opacity.reset();
    off.fill.reset();
    off.style.enabled = false;
    const std::vector<StylePreset> styles{gold, textured, off, StylePreset{}};

    const AslWrite w = writeAsl(styles);
    CHECK(w.error.empty() && w.warnings.empty());
    CHECK(w.bytes.size() > 12 && w.bytes.size() % 4 == 0 && std::memcmp(w.bytes.data(), "\0\x02" "8BSL\0\x03", 8) == 0);
    const AslRead r = readAsl(w.bytes, "Mes styles");
    CHECK(r.error.empty() && r.warnings.empty());
    CHECK(r.group.name == "Mes styles" && r.group.items.size() == 4);
    CHECK(r.patterns.size() == 1 && r.patterns[0].pattern.rgba == grid.rgba); // le motif n'est écrit qu'une fois
    if (r.group.items.size() == 4) {
        const StylePreset& a = r.group.items[0];
        CHECK(a.name == "Or" && a.blend == BlendMode::Screen && a.opacity == 204 && a.fill == 64);
        CHECK(a.style.items.size() == 3 && a.style.items[0].kind == FxKind::Stroke && a.style.items[0].size == 4 &&
              a.style.items[0].position == StrokePosition::Inside);
        // Options de fusion seulement si le style en porte
        CHECK(!r.group.items[1].blend && !r.group.items[1].opacity && !r.group.items[1].fill);
        const auto& t = r.group.items[1].style.items;
        CHECK(t.size() == 2 && t[0].kind == FxKind::BevelEmboss && t[0].texture && t[0].pattern.rgba == grid.rgba && t[0].patternScale == 0.5f);
        CHECK(t.size() == 2 && t[1].kind == FxKind::PatternOverlay && t[1].pattern.name == "Grille" && t[1].pattern.rgba == grid.rgba);
        // Styles éteints : chaque effet l'est ; noms uniques sans tenir compte de la casse, nom vide « Style N »
        const StylePreset& o = r.group.items[2];
        CHECK(o.name == "or 2" && o.style.enabled && o.style.items.size() == 3 &&
              std::none_of(o.style.items.begin(), o.style.items.end(), [](const Effect& e) { return e.enabled; }));
        CHECK(r.group.items[3].name == "Style 4");
    }
    // Identifiants en forme d'UUID, différents d'un rang à l'autre
    CHECK(aslStyleId(3, "Or").size() == 36 && aslStyleId(3, "Or") != aslStyleId(4, "Or"));
    // Nom du groupe : vide, ou celui d'un groupe prédéfini
    CHECK(aslGroupName("  ") == "Styles importés");
    CHECK(aslGroupName(builtinStyles()[0].name) == builtinStyles()[0].name + " 2");

    // Fichier fait à la main : noms répétés, options de fusion et effets inconnus, motif absent
    const auto library = [](const Descriptor& lefx, const std::optional<Descriptor>& blend, const std::vector<std::string>& names) {
        Writer f;
        f.u16(2);
        f.tag("8BSL");
        f.u16(3);
        f.u32(0);
        f.u32(static_cast<uint32_t>(names.size()));
        for (const std::string& n : names) {
            Descriptor st("Styl");
            st.with("documentMode", Value::obj(Descriptor("documentMode"))).with("Lefx", Value::obj(lefx));
            if (blend) st.with("blendOptions", Value::obj(*blend));
            Writer b;
            writeVersioned(b, Descriptor().with("Nm  ", Value::str(n)).with("Idnt", Value::str("x")));
            writeVersioned(b, st);
            b.u8(7); // longueur impaire : le bourrage n'est pas compté
            f.u32(static_cast<uint32_t>(b.out.size()));
            f.bytes(b.out);
            f.pad(4);
        }
        return f.out;
    };
    Descriptor lefx;
    lefx.with("Scl ", Value::unit("#Prc", 100))
        .with("masterFXSwitch", Value::boolean(false))
        .with("SoFi", Value::obj(Descriptor("SoFi").with("enab", Value::boolean(true)).with("Clr ", Value::obj(colorToDesc({1, 0, 0})))))
        .with("patternFill", Value::obj(Descriptor("patternFill").with("Ptrn", Value::obj(Descriptor("Ptrn").with("Nm  ", Value::str("Bulles")).with("Idnt", Value::str("b-1"))))))
        .with("futureFX", Value::obj(Descriptor("futureFX")));
    Descriptor blend("blendOptions");
    blend.with("Md  ", Value::enumeration("BlnM", "multiply")).with("Opct", Value::unit("#Prc", 40)).with("fillOpacity", Value::unit("#Prc", 0)).with("knockout", Value::integer(1));
    const AslRead h = readAsl(library(lefx, blend, {"Rouge", "", "rouge", "  "}), "");
    CHECK(h.error.empty() && h.group.name == "Styles importés" && h.group.items.size() == 4);
    if (h.group.items.size() == 4) {
        CHECK(h.group.items[0].name == "Rouge" && h.group.items[1].name == "Style 2" && h.group.items[2].name == "rouge 2" && h.group.items[3].name == "Style 4");
        const StylePreset& s = h.group.items[0];
        CHECK(s.blend == BlendMode::Multiply && s.opacity == 102 && s.fill == 0);
        CHECK(s.style.items.size() == 2 && !s.style.items[0].enabled);
    }
    const auto warned = [&](const char* a, const char* b) {
        return std::any_of(h.warnings.begin(), h.warnings.end(), [&](const std::string& x) { return x.find(a) != std::string::npos && x.find(b) != std::string::npos; });
    };
    CHECK(warned("futureFX", "knockout") && warned("Rouge", "futureFX") && warned("Bulles", "Motifs absents"));

    // Fichier tronqué, autre signature ou version, aucun style : erreur
    for (size_t cut = 0; cut < w.bytes.size(); ++cut) {
        const AslRead x = readAsl(View(w.bytes.data(), cut), "x");
        if (x.error.empty()) {
            CHECK(!"fichier tronqué lu");
            break;
        }
        CHECK(x.group.items.empty() && x.patterns.empty());
    }
    std::vector<uint8_t> bad = w.bytes;
    bad[5] = 'P';
    CHECK(!readAsl(bad, "x").error.empty());
    bad = w.bytes;
    bad[7] = 2;
    CHECK(!readAsl(bad, "x").error.empty());
    CHECK(!readAsl(writeAsl({}).bytes, "x").error.empty());
    // Nombre de styles au-delà des données
    const uint8_t huge[] = {0, 2, '8', 'B', 'S', 'L', 0, 3, 0, 0, 0, 0, 0xff, 0xff, 0xff, 0xff};
    CHECK(!readAsl(huge, "x").error.empty());
    // Octets abîmés : jamais d'arrêt
    for (size_t i = 0; i < w.bytes.size(); ++i) {
        std::vector<uint8_t> c = w.bytes;
        c[i] ^= 0xa5;
        (void)readAsl(c, "x");
    }
}

static void testStyleLayers()
{
    // Créer un calque : l'ombre portée passe sous le calque, l'incrustation couleur au-dessus, écrêtée ; l'image
    // reste la même (à l'arrondi près)
    Document d(60, 40);
    d.addLayer("Calque 1");
    Layer& l = d.layer(0);
    std::vector<uint8_t> red(20 * 10 * 4);
    for (size_t k = 0; k < red.size(); k += 4) {
        red[k] = 255;
        red[k + 3] = 255;
    }
    l.pixels.writeRect({20, 15, 20, 10}, red.data(), 20 * 4);
    LayerStyle st;
    Effect shadow = defaultEffect(FxKind::DropShadow);
    CHECK(shadow.opacity == 0.35f && shadow.distance == 3 && shadow.size == 7 && defaultEffect(FxKind::InnerShadow).opacity == 0.75f);
    Effect overlay = defaultEffect(FxKind::ColorOverlay);
    overlay.color = {0, 0, 1};
    overlay.opacity = 0.5f;
    st.items = {overlay, shadow};
    l.style = std::make_shared<const LayerStyle>(st);
    std::vector<uint8_t> before(60 * 40 * 4), after(60 * 40 * 4);
    d.composite(d.bounds(), before.data(), 60 * 4);
    CHECK(d.createStyleLayers(0) == 2);
    CHECK(d.layerCount() == 3);
    CHECK(d.layer(0).name == "Ombre portée de Calque 1");
    CHECK(d.layer(0).blend == BlendMode::Multiply && !d.layer(0).clipped);
    CHECK(!d.layer(1).style && d.layer(1).name == "Calque 1");
    CHECK(d.layer(2).name == "Incrustation couleur de Calque 1");
    CHECK(d.layer(2).clipped && d.layer(2).opacity == 128);
    CHECK(d.active() == 1);
    d.composite(d.bounds(), after.data(), 60 * 4);
    int worst = 0;
    for (size_t k = 0; k < before.size(); ++k) worst = std::max(worst, std::abs(int(before[k]) - int(after[k])));
    CHECK(worst <= 3);
}

// Grand style sur un grand calque : la fusion par tuiles (cartes des effets gardées d'une tuile à l'autre) donne
// l'image calculée d'un bloc, et vite (Ombre portée très loin et très floue : l'interface se figeait)
// Panneau Actions : ensembles, actions et étapes gardés en JSON ; noms par défaut ; noms des fichiers d'un traitement par lots
static void testActionsModel()
{
    ActionSet set{"Actions par défaut", {}};
    Action a;
    a.name = "Inverser et flouter";
    a.functionKey = 5;
    a.shift = true;
    a.color = 2;
    a.steps.push_back({"image.adjustments.invert", "Négatif", true, false, false, {}, {}});
    a.steps.push_back({"filter.blur.gaussianBlur", "Flou gaussien", false, true, true, {"4,5", "« x »"}, {"Rayon : 4,5 pixels"}});
    set.actions.push_back(a);
    const std::vector<ActionSet> sets{set, ActionSet{"Vide", {}}};
    const auto back = actionsFromJson(actionsToJson(sets));
    CHECK(back && *back == sets);
    CHECK(!actionsFromJson("{}"));
    CHECK(!actionsFromJson("pas du json"));
    CHECK(!actionsFromJson(R"({"imagineActions":1,"sets":[{"name":"a","actions":[{"name":"b","steps":[{"label":"sans commande"}]}]}]})"));
    CHECK(nextActionName({"Action 1", "Action 3"}, "Action") == "Action 2");
    CHECK(nextActionName({}, "Ensemble") == "Ensemble 1");


    // Dénomination : [Nom du document][extension] par défaut ; numéros, lettres, dates, texte, caractères interdits
    using P = BatchNamePart;
    const BatchDate date{2026, 3, 7};
    CHECK(batchFileName({P{BatchName::DocName, {}}, P{BatchName::Extension, {}}}, "Photo", ".JPG", 1, date) == "Photo.jpg");
    CHECK(batchFileName({P{BatchName::DocNameUpper, {}}, P{BatchName::Text, "_"}, P{BatchName::Serial3, {}}, P{BatchName::ExtensionUpper, {}}}, "Photo", ".png", 7,
                        date) == "PHOTO_007.PNG");
    CHECK(batchFileName({P{BatchName::LetterLower, {}}}, "x", "", 28, date) == "ab");
    CHECK(batchFileName({P{BatchName::LetterUpper, {}}}, "x", "", 3, date) == "C");
    CHECK(batchFileName({P{BatchName::DDMMYY, {}}, P{BatchName::Text, "-"}, P{BatchName::YYYYMMDD, {}}, P{BatchName::Text, "-"}, P{BatchName::MMDD, {}}}, "x", "",
                        1, date) == "070326-20260307-0307");
    CHECK(batchFileName({P{BatchName::DocNameLower, {}}, P{BatchName::Text, "a:b?"}}, "Ab", "", 1, date) == "aba_b_");
    CHECK(batchFileName({P{BatchName::Text, "a:b?"}}, "x", "", 1, date, {false, false, true}) == "a:b?");
    CHECK(batchFileName({P{BatchName::Text, "a:b?"}}, "x", "", 1, date, {false, true, false}) == "a_b?");
}

static void testStyleTiles()
{
    Document d(1500, 1100);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("forme");
    d.layer(1).pixels.fillRect({250, 200, 1000, 700}, {40, 90, 200, 255});
    d.layer(1).pixels.fillRect({500, 400, 300, 200}, {0, 0, 0, 0}); // un trou : effets intérieurs et contours dedans
    LayerStyle st;
    Effect shadow = defaultEffect(FxKind::DropShadow);
    shadow.distance = 300;
    shadow.size = 200;
    shadow.spread = 0.2f;
    Effect glow = defaultEffect(FxKind::OuterGlow);
    glow.size = 120;
    Effect inner = defaultEffect(FxKind::InnerShadow);
    inner.size = 60;
    inner.distance = 40;
    Effect stroke = defaultEffect(FxKind::Stroke);
    stroke.size = 25;
    Effect bevel = defaultEffect(FxKind::BevelEmboss);
    bevel.size = 30;
    st.items = {shadow, glow, inner, stroke, bevel};
    d.layer(1).style = std::make_shared<const LayerStyle>(st);
    const size_t n = static_cast<size_t>(d.width()) * d.height() * 4;
    std::vector<uint8_t> whole(n), tiled(n);
    d.composite(d.bounds(), whole.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
    const auto t0 = std::chrono::steady_clock::now();
    for (int y = 0; y < d.height(); y += kTile)
        for (int x = 0; x < d.width(); x += kTile) {
            const Rect r = Rect{x, y, kTile, kTile}.intersected(d.bounds());
            d.composite(r, tiled.data() + (static_cast<size_t>(y) * d.width() + x) * 4, static_cast<std::ptrdiff_t>(d.width()) * 4);
        }
    const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    int worst = 0;
    for (size_t i = 0; i < n; ++i) worst = std::max(worst, std::abs(whole[i] - tiled[i]));
    if (worst > 1) std::fprintf(stderr, "style par tuiles : écart %d\n", worst);
    CHECK(worst <= 1);
    if (secs > 20) std::fprintf(stderr, "style par tuiles : %.1f s\n", secs);
    CHECK(secs < 20);

    // Les cartes gardées suivent ce qui change : le style, l'éclairage global, les pixels (comparés à une copie du
    // document, rendue d'un bloc)
    const auto same = [&](const Document& doc) {
        std::vector<uint8_t> a(n), b(n);
        for (int y = 0; y < doc.height(); y += kTile)
            for (int x = 0; x < doc.width(); x += kTile) {
                const Rect r = Rect{x, y, kTile, kTile}.intersected(doc.bounds());
                doc.composite(r, a.data() + (static_cast<size_t>(y) * doc.width() + x) * 4, static_cast<std::ptrdiff_t>(doc.width()) * 4);
            }
        Document copy = doc;
        copy.layer(1).uid = newLayerUid(); // pas de cartes gardées pour la copie
        copy.composite(copy.bounds(), b.data(), static_cast<std::ptrdiff_t>(copy.width()) * 4);
        int diff = 0;
        for (size_t i = 0; i < n; ++i) diff = std::max(diff, std::abs(a[i] - b[i]));
        return diff <= 1;
    };
    st.items[0].distance = 120;
    d.layer(1).style = std::make_shared<const LayerStyle>(st);
    CHECK(same(d));
    d.light.angle = 30;
    CHECK(same(d));
    d.layer(1).pixels.fillRect({300, 250, 100, 100}, {0, 0, 0, 0});
    CHECK(same(d));
}

// Document des mesures de PhotoCraft : fond blanc, calque orange x 100..299, y 75..224, un effet
static Document orangeDocument(const Effect& e)
{
    Document d(400, 300);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.addLayer("orange");
    d.layer(1).pixels.fillRect({100, 75, 200, 150}, {255, 128, 0, 255});
    d.layer(1).style = std::make_shared<const LayerStyle>(LayerStyle{true, {e}});
    return d;
}

static std::vector<Rgba8> renderAll(const Document& d)
{
    std::vector<Rgba8> px(static_cast<size_t>(d.width()) * static_cast<size_t>(d.height()));
    d.composite(d.bounds(), reinterpret_cast<uint8_t*>(px.data()), static_cast<std::ptrdiff_t>(d.width()) * 4);
    return px;
}

// Lueurs : bruit de la lueur interne, dégradé, variation, anticrénelage, technique Précise sur des pixels
// transparents (mesures de PhotoCraft dans Photoshop)
static void testGlowDetails()
{
    const auto glow = [](FxKind kind) {
        Effect g = defaultEffect(kind);
        g.blend = BlendMode::Normal;
        g.opacity = 1;
        g.color = {0, 0, 0};
        g.size = 10;
        g.range = 0.5f;
        g.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
        return g;
    };
    const auto at = [](const std::vector<Rgba8>& px, int x, int y) { return px[static_cast<size_t>(y) * 400 + static_cast<size_t>(x)]; };
    // Bruit 50 d'une lueur interne : 260 à 430 pixels sans lueur dans la bande du haut (343 dans Photoshop), un noir
    // plein, et au bord un mélange de lueur entière et partielle
    for (const auto& [noise, lo, hi] : {std::tuple{0.5f, 260, 430}, std::tuple{1.0f, 400, 580}}) {
        Effect g = glow(FxKind::InnerGlow);
        g.noise = noise;
        const auto px = renderAll(orangeDocument(g));
        int gone = 0, full = 0, light = 0;
        for (int y = 75; y <= 83; ++y)
            for (int x = 110; x <= 289; ++x) gone += at(px, x, y).g == 128;
        for (int x = 110; x <= 289; ++x) {
            full += at(px, x, 75).g == 0;
            light += at(px, x, 75).g >= 30;
        }
        CHECK(gone >= lo && gone <= hi && at(px, 200, 150).g == 128);
        if (noise == 0.5f) CHECK(full >= 45 && full <= 117 && light >= 27);
    }
    // Lueur interne en dégradé : elle colore tout le calque, de l'arrêt gauche au bord à l'arrêt droit au centre
    {
        Effect g = glow(FxKind::InnerGlow);
        g.fill = FxFill::Gradient;
        auto px = renderAll(orangeDocument(g));
        CHECK(at(px, 200, 75).r < 40 && (at(px, 200, 150) == Rgba8{255, 255, 255, 255}) && (at(px, 110, 150) == Rgba8{255, 255, 255, 255}));
        for (int y = 75; y < 84; ++y) CHECK(at(px, 200, y).r < at(px, 200, y + 1).r);
        g.center = true;
        px = renderAll(orangeDocument(g));
        CHECK(at(px, 200, 150).r == 0 && at(px, 200, 75).r > 200);
    }
    // Variation : disperse les couleurs d'un dégradé dans sa portée seulement, rien d'une couleur unie ni des réglages
    // non mesurés
    {
        Effect g = glow(FxKind::OuterGlow);
        g.fill = FxFill::Gradient;
        g.gradient.stops = {{0.f, {1, 0, 0}}, {1.f, {0, 0, 1}}};
        const Rgba8 flat = at(renderAll(orangeDocument(g)), 110, 74);
        for (float jitter : {0.5f, 1.0f}) {
            g.jitter = jitter;
            const auto px = renderAll(orangeDocument(g));
            int moved = 0, below = 0;
            for (int x = 110; x < 290; ++x) {
                moved += !(at(px, x, 74) == flat);
                below += !(at(px, x, 40) == Rgba8{255, 255, 255, 255});
            }
            CHECK(moved >= 60 && below == 0);
        }
        const auto ignores = [&](Effect e) {
            e.jitter = 1;
            const auto with = renderAll(orangeDocument(e));
            e.jitter = 0;
            return with == renderAll(orangeDocument(e));
        };
        Effect other = g;
        other.blend = BlendMode::Multiply;
        CHECK(ignores(other));
        other = g;
        other.spread = 0.2f;
        CHECK(ignores(other));
        other = g;
        other.noise = 0.2f;
        CHECK(ignores(other));
        other = g;
        other.fill = FxFill::Color;
        CHECK(ignores(other));
        // Lueur interne (PhotoCraft #14925) : la rangée du bord se disperse, l'intérieur garde l'arrêt de droite ; Précis
        // et Centre ne sont pas mesurés
        Effect in = glow(FxKind::InnerGlow);
        in.fill = FxFill::Gradient;
        in.gradient.stops = g.gradient.stops;
        const auto still = renderAll(orangeDocument(in));
        in.jitter = 1;
        const auto px = renderAll(orangeDocument(in));
        int moved = 0;
        for (int x = 110; x < 290; ++x) moved += !(at(px, x, 75) == at(still, x, 75));
        CHECK(moved >= 60 && at(px, 200, 150) == at(still, 200, 150));
        other = in;
        other.precise = true;
        CHECK(ignores(other));
        other = in;
        other.center = true;
        CHECK(ignores(other));
    }
    // Lissé, contour Gaussienne : un pixel de plus en haut et à gauche, un de moins en bas et à droite
    // (PhotoCraft lui-même est à 5 niveaux au plus de Photoshop)
    {
        Effect g = glow(FxKind::OuterGlow);
        g.contour = builtinContours()[5];
        g.antiAlias = true;
        const auto px = renderAll(orangeDocument(g));
        const int near[] = {2, 17, 51, 108, 175, 223, 245, 252, 254, 255}, far[] = {11, 37, 86, 153, 210, 240, 251, 254, 255};
        for (int k = 0; k < 10; ++k) CHECK(std::abs(at(px, 200, 74 - k).r - near[k]) <= 5 && std::abs(at(px, 99 - k, 150).r - near[k]) <= 5);
        for (int k = 0; k < 9; ++k) CHECK(std::abs(at(px, 200, 225 + k).r - far[k]) <= 5 && std::abs(at(px, 300 + k, 150).r - far[k]) <= 5);
    }
    // Précise, taille 5 : sous des carrés à 50 % et 25 %, la lueur s'affaiblit avec l'alpha manquant
    {
        Document d(240, 120);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("carrés");
        d.layer(1).pixels.fillRect({20, 40, 40, 40}, {255, 128, 0, 255});
        d.layer(1).pixels.fillRect({100, 40, 40, 40}, {128, 64, 0, 128});
        d.layer(1).pixels.fillRect({180, 40, 40, 40}, {64, 32, 0, 64});
        Effect g = glow(FxKind::OuterGlow);
        g.size = 5;
        g.precise = true;
        d.layer(1).style = std::make_shared<const LayerStyle>(LayerStyle{true, {g}});
        std::vector<Rgba8> px = renderAll(d);
        CHECK(near(px[60 * 240 + 120], Rgba8{139, 75, 11, 255}) && near(px[60 * 240 + 200], Rgba8{89, 57, 25, 255}));
    }
}

// Incrustation en dégradé : centre sur un pixel, échelle d'un linéaire, cadre des pixels à moitié opaques, Simuler
static void testGradientOverlayLayout()
{
    const auto overlay = [](GradientType style, float scale) {
        Effect g = defaultEffect(FxKind::GradientOverlay);
        g.gradient.style = style;
        g.gradient.scale = scale;
        // Noir à blanc, Classique, Lissage 100 % : la courbe -u³ + 1,5 u² + 0,5 u sur 97 arrêts
        g.gradient.stops.clear();
        for (int k = 0; k <= 96; ++k) {
            const float u = static_cast<float>(k) / 96, v = std::clamp(-u * u * u + 1.5f * u * u + 0.5f * u, 0.0f, 1.0f);
            g.gradient.stops.push_back({u, {v, v, v}});
        }
        return g;
    };
    const int xs[12] = {100, 101, 125, 150, 175, 199, 200, 225, 250, 275, 298, 299}, ys[12] = {75, 76, 94, 112, 131, 149, 150, 168, 187, 205, 223, 224};
    const auto check = [&](const Effect& g, const std::vector<int>& row, const std::vector<int>& column) {
        const auto px = renderAll(orangeDocument(g));
        for (size_t i = 0; i < row.size(); ++i) CHECK(std::abs(px[150 * 400 + static_cast<size_t>(xs[i])].r - row[i]) <= 2);
        for (size_t i = 0; i < column.size(); ++i) CHECK(std::abs(px[static_cast<size_t>(ys[i]) * 400 + 200].r - column[i]) <= 2);
    };
    check(overlay(GradientType::Radial, 1), {255, 255, 255, 179, 76, 2, 0, 76, 179, 255, 255, 255}, {255, 253, 202, 130, 53, 2, 0, 49, 125, 199, 251, 253});
    check(overlay(GradientType::Angle, 1), {203, 203, 203, 203, 203, 203, 52, 52, 52, 52, 52, 52}, {0, 0, 0, 0, 0, 0, 52, 128, 128, 128, 128, 128});
    check(overlay(GradientType::Diamond, 1), {255, 255, 255, 182, 77, 2, 0, 77, 182, 255, 255, 255}, {255, 255, 205, 132, 54, 2, 0, 50, 128, 201, 253, 255});
    check(overlay(GradientType::Linear, 0.5f), {}, {255, 255, 255, 255, 205, 132, 128, 54, 0, 0, 0, 0});
    check(overlay(GradientType::Linear, 0.1f), {}, {255, 255, 255, 255, 255, 150, 128, 0, 0, 0, 0, 0});
    // Cadre impair, ou remplissage : inchangés
    FillContent f = overlay(GradientType::Radial, 1).gradient;
    CHECK(fillGradientPosition(f, {0, 0, 21, 20}, 4.5f, 6.5f, true) == fillGradientPosition(f, {0, 0, 21, 20}, 4.5f, 6.5f));
    CHECK(fillGradientPosition(f, {100, 75, 200, 150}, 199.5f, 150.5f) == fillGradientPosition(f, {100, 75, 200, 150}, 200.5f, 150.5f));

    // Aligné sur le calque : le cadre des pixels d'au moins 50 % d'opacité (49 % : le seul carré opaque)
    const auto squares = [&](int percent) {
        Document d(240, 120);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("carrés");
        const auto a = static_cast<uint8_t>(std::lround(percent * 2.55));
        d.layer(1).pixels.fillRect({20, 40, 40, 40}, {255, 128, 0, 255});
        d.layer(1).pixels.fillRect({180, 40, 40, 40}, {a, static_cast<uint8_t>(a / 2), 0, a});
        Effect g = defaultEffect(FxKind::GradientOverlay);
        g.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
        g.gradient.angle = 0;
        d.layer(1).style = std::make_shared<const LayerStyle>(LayerStyle{true, {g}});
        const auto px = renderAll(d);
        return std::array<int, 3>{px[60 * 240 + 20].r, px[60 * 240 + 40].r, px[60 * 240 + 59].r};
    };
    const auto nearAll = [](const std::array<int, 3>& got, const std::array<int, 3>& want) {
        return std::abs(got[0] - want[0]) <= 2 && std::abs(got[1] - want[1]) <= 2 && std::abs(got[2] - want[2]) <= 2;
    };
    CHECK(nearAll(squares(1), {0, 128, 249}) && nearAll(squares(49), {0, 128, 249}));
    CHECK(nearAll(squares(51), {0, 26, 50}));

    // Simuler : le bruit de PhotoCraft (dither_noise(8, 246) = 65535/65536, dither_noise(0, 0) = 0)
    CHECK(img::fillDither(0, 0) == -0.5f && img::fillDither(8, 246) == 65535.0f / 65536.0f - 0.5f);
    // D'un niveau au plus, dans le calque seulement
    Effect g = defaultEffect(FxKind::GradientOverlay);
    g.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
    const auto plain = renderAll(orangeDocument(g));
    g.gradient.dither = true;
    const auto dithered = renderAll(orangeDocument(g));
    int changed = 0, worst = 0;
    for (size_t i = 0; i < plain.size(); ++i) {
        const int d = std::abs(plain[i].r - dithered[i].r);
        worst = std::max(worst, d);
        changed += d > 0;
    }
    CHECK(worst == 1 && changed > 1000 && plain[0] == dithered[0]);
    // La transparence du dégradé d'un effet, et son milieu
    g.gradient.dither = false;
    g.gradient.opacity = {{0.f, 0.f}, {1.f, 0.f}};
    const auto clear = renderAll(orangeDocument(g));
    CHECK(clear != plain);
    g.gradient.opacity.clear();
    g.gradient.midpoints = {0.1f};
    CHECK(renderAll(orangeDocument(g)) != plain);
    g.gradient.midpoints.clear();

    // Groupe : un masque qui révèle tout, sans pixels, étend le dégradé au document
    Document d(40, 40);
    d.addLayer("fond");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    const int a = d.addLayer("a");
    d.layer(a).pixels.fillRect({0, 10, 40, 10}, {255, 0, 0, 255});
    const int grp = d.groupLayers(a, a, "Groupe 1");
    g.gradient.dither = false;
    d.layer(grp).style = std::make_shared<const LayerStyle>(LayerStyle{true, {g}});
    CHECK(renderAll(d)[10 * 40 + 5].r > 240);
    d.layer(grp).mask = LayerMask(255);
    CHECK(near(renderAll(d)[10 * 40 + 5], Rgba8{191, 191, 191, 255}));
}

// Motif réduit : chaque pixel du motif compte, même sous 12,5 % (PhotoCraft #11304)
static void testReducedPatterns()
{
    const auto make = [](int n, const auto& black) {
        Pattern p{"motif", n, n, std::vector<uint8_t>(static_cast<size_t>(n * n) * 4, 255)};
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
                if (black(x, y)) std::fill_n(&p.rgba[static_cast<size_t>(y * n + x) * 4], 3, uint8_t(0));
        return p;
    };
    const Pattern diagonals = make(16, [](int x, int y) { return (x + y) % 4 == 0; });
    for (double scale : {0.045, 0.011}) {
        const PatternTile s(diagonals.rgba, 16, 16, scale);
        for (int y = 0; y < 12; ++y)
            for (int x = 0; x < 12; ++x) CHECK(std::abs(s.at(x + 0.5, y + 0.5)[0] - 0.75f) < 0.05f);
    }
    const Pattern stripes = make(8, [](int x, int) { return x % 2 == 0; });
    FillContent f{.kind = FillContent::Kind::Pattern};
    f.patternWidth = f.patternHeight = 8;
    f.patternPixels = stripes.rgba;
    uint8_t row[16 * 4];
    f.scale = 0.25f;
    renderFillRow(f, {0, 0, 16, 16}, 0, 0, 16, row);
    for (int x = 0; x < 16; ++x) CHECK(std::abs(row[x * 4] - 128) <= 1 && row[x * 4 + 3] == 255);
    // À 100 %, le motif exact, répété
    f.scale = 1;
    renderFillRow(f, {0, 0, 16, 16}, -3, 5, 16, row);
    for (int x = 0; x < 16; ++x) CHECK(row[x * 4] == ((x - 3) % 2 == 0 ? 0 : 255));
    // Lié : depuis le coin du calque ; sinon depuis l'origine du document ; le décalage s'ajoute
    const auto first = [&](Rect frame) {
        renderFillRow(f, frame, 0, 5, 16, row);
        return row[0];
    };
    CHECK(first({3, 0, 16, 16}) != first({0, 0, 16, 16}));
    f.align = false;
    CHECK(first({3, 0, 16, 16}) == first({0, 0, 16, 16}));
    const uint8_t origin = first({0, 0, 16, 16});
    f.patternX = 1;
    CHECK(first({0, 0, 16, 16}) != origin);
    {
        // PhotoCraft #19912 : un motif lié, masqué par une sélection (151, 0), garde ses carreaux en place quand le masque
        // s'en va ou que « Lier au calque » change
        Layer l;
        FillContent linked = f;
        linked.align = true;
        linked.patternX = linked.patternY = 0;
        l.fill = std::make_shared<const FillContent>(linked);
        l.mask = maskFromSelection(Mask::rect(300, 200, {151, 0, 149, 200}), true);
        const Rect canvas{0, 0, 300, 200};
        const auto anchor = patternAnchor(l, canvas);
        CHECK(anchor && (*anchor)[0] == 151 && (*anchor)[1] == 0);
        const auto shown = [&] {
            uint8_t px[8 * 4];
            renderFillRow(*l.fill, fillFrame(l, canvas), 160, 3, 8, px);
            return std::vector<uint8_t>(px, px + sizeof px);
        };
        const auto before = shown();
        auto at = patternAnchor(l, canvas);
        l.mask.reset();
        CHECK(shown() != before);
        keepPatternTiles(l, at, canvas);
        CHECK(shown() == before && l.fill->patternX == 151);
        at = patternAnchor(l, canvas);
        linked = *l.fill;
        linked.align = false;
        l.fill = std::make_shared<const FillContent>(linked);
        keepPatternTiles(l, at, canvas);
        CHECK(shown() == before);
        CHECK(!patternAnchor(Layer{}, canvas));
    }
    // À 90°, les bandes verticales deviennent horizontales
    f.patternX = 0;
    f.patternAngle = 90;
    renderFillRow(f, {0, 0, 16, 16}, 0, 5, 16, row);
    for (int x = 1; x < 16; ++x) CHECK(row[x * 4] == row[0]);
    const uint8_t line = row[0];
    renderFillRow(f, {0, 0, 16, 16}, 0, 6, 16, row);
    CHECK(std::abs(row[0] - line) > 200);
    f.patternX = 2.5f, f.patternY = -3.25f, f.align = true;
    std::vector<uint8_t> bytes = encodeFill(f);
    const auto back = decodeFill(bytes.data(), bytes.size());
    CHECK(back && back->patternAngle == 90 && back->patternX == 2.5f && back->patternY == -3.25f && back->align);
    // Fichier d'avant : sans la place du motif, il part de l'origine du document
    bytes.resize(bytes.size() - 20);
    const auto old = decodeFill(bytes.data(), bytes.size());
    CHECK(old && old->patternWidth == 8 && old->patternAngle == 0 && !old->align);
}

static void testLayerStyles()
{
    // Document de la mesure de PhotoCraft (#14950) : fond blanc, calque orange x 100..299, y 75..224
    const auto make = [](const Effect& e) {
        Document d(400, 300);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("orange");
        d.layer(1).pixels.fillRect({100, 75, 200, 150}, {255, 128, 0, 255});
        LayerStyle st;
        st.items.push_back(e);
        d.layer(1).style = std::make_shared<const LayerStyle>(st);
        return d;
    };
    const auto pixel = [](const Document& d, int x, int y) {
        uint8_t px[4];
        d.composite({x, y, 1, 1}, px, 4);
        return Rgba8{px[0], px[1], px[2], px[3]};
    };
    // Lueur externe noire, Normal 100 %, Plus flou, Étendue 50 % : la couche R vers l'extérieur du bord haut
    // (mesurée sur Photoshop, à 2 niveaux près)
    const auto glowProfile = [&](float size, std::vector<int> want) {
        Effect g = defaultEffect(FxKind::OuterGlow);
        g.blend = BlendMode::Normal;
        g.opacity = 1;
        g.color = {0, 0, 0};
        g.size = size;
        const Document d = make(g);
        for (size_t k = 0; k < want.size(); ++k) {
            const int r = pixel(d, 200, 74 - static_cast<int>(k)).r;
            if (std::abs(r - want[k]) > 3) {
                std::fprintf(stderr, "lueur taille %g, %zu px : %d au lieu de %d\n", size, k, r, want[k]);
                CHECK(false);
            }
        }
        CHECK((pixel(d, 200, 150) == Rgba8{255, 128, 0, 255})); // le calque couvre sa lueur
    };
    glowProfile(10, {26, 72, 113, 148, 179, 204, 225, 240, 250, 255});
    glowProfile(3, {86, 199, 255});
    glowProfile(1, {128, 255});
    // Contour plat (toujours 100 %), Plus flou : alpha de la lueur vers l'extérieur d'un bord droit, puis rien à Taille px
    // (mesuré sur Photoshop, PhotoCraft #15006)
    const auto flatProfile = [&](float size, std::vector<int> alpha) {
        Effect g = defaultEffect(FxKind::OuterGlow);
        g.blend = BlendMode::Normal;
        g.opacity = 1;
        g.color = {0, 0, 0};
        g.size = size;
        g.contour = {"Plat", {{0.f, 1.f}, {1.f, 1.f}}, true};
        const Document d = make(g);
        alpha.push_back(0);
        alpha.push_back(0);
        for (size_t k = 0; k < alpha.size(); ++k) {
            const int a = 255 - pixel(d, 200, 74 - static_cast<int>(k)).r;
            if (std::abs(a - alpha[k]) > 3) {
                std::fprintf(stderr, "lueur plate taille %g, %zu px : %d au lieu de %d\n", size, k + 1, a, alpha[k]);
                CHECK(false);
            }
        }
    };
    flatProfile(2, {255});
    flatProfile(4, {255, 255, 133});
    flatProfile(10, {255, 255, 255, 255, 255, 213, 127, 64, 21});

    // Valeurs d'usine : ombre portée 35 %, distance 3, taille 7 ; ombre interne 75 %, 5, 5 (PhotoCraft)
    const Effect factory = defaultEffect(FxKind::DropShadow), innerFactory = defaultEffect(FxKind::InnerShadow);
    CHECK(factory.opacity == 0.35f && factory.distance == 3 && factory.size == 7);
    CHECK(innerFactory.opacity == 0.75f && innerFactory.distance == 5 && innerFactory.size == 5 && innerFactory.angle == 90 && factory.angle == 120);
    // Ombre portée en Produit, 75 %, 120°, distance 5 : décalée de (3, 4) vers le bas à droite
    Effect shadow = factory;
    shadow.opacity = 0.75f;
    shadow.distance = shadow.size = 5;
    {
        const Document d = make(shadow);
        CHECK(pixel(d, 302, 150).r < 200);           // à droite du calque, dans l'ombre
        CHECK(pixel(d, 98, 150).r == 255);           // du côté de la lumière : rien
        CHECK((pixel(d, 200, 150) == Rgba8{255, 128, 0, 255}));
        CHECK(pixel(d, 380, 280).r == 255);
        // Masquer tous les effets : plus d'ombre
        Document hidden = make(defaultEffect(FxKind::DropShadow));
        LayerStyle st = *hidden.layer(1).style;
        st.enabled = false;
        hidden.layer(1).style = std::make_shared<const LayerStyle>(st);
        CHECK(pixel(hidden, 302, 150).r == 255);
    }
    // Contour extérieur de 3 px, rouge, opaque
    {
        Effect st = defaultEffect(FxKind::Stroke);
        st.color = {1, 0, 0};
        const Document d = make(st);
        CHECK((pixel(d, 98, 150) == Rgba8{255, 0, 0, 255}));
        CHECK((pixel(d, 97, 150) == Rgba8{255, 0, 0, 255}));
        CHECK((pixel(d, 95, 150) == Rgba8{255, 255, 255, 255}));
        CHECK((pixel(d, 100, 150) == Rgba8{255, 128, 0, 255}));
        // Intérieur : il recouvre le bord du calque
        st.position = StrokePosition::Inside;
        const Document in = make(st);
        CHECK((pixel(in, 100, 150) == Rgba8{255, 0, 0, 255}));
        CHECK((pixel(in, 98, 150) == Rgba8{255, 255, 255, 255}));
    }
    // Incrustation couleur : le calque devient bleu, l'extérieur ne change pas
    {
        Effect c = defaultEffect(FxKind::ColorOverlay);
        c.color = {0, 0, 1};
        const Document d = make(c);
        CHECK((pixel(d, 200, 150) == Rgba8{0, 0, 255, 255}));
        CHECK((pixel(d, 50, 50) == Rgba8{255, 255, 255, 255}));
    }
    // Incrustation en dégradé (gris clair → blanc, 90°) : sombre en bas, clair en haut
    {
        const Document d = make(defaultEffect(FxKind::GradientOverlay));
        CHECK(pixel(d, 200, 76).r > pixel(d, 200, 222).r);
        // Noir → blanc : au milieu, Perceptive est plus sombre que Classique ; un milieu à 25 % éclaircit
        Effect g = defaultEffect(FxKind::GradientOverlay);
        g.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
        const int classic = pixel(make(g), 200, 150).r;
        g.gradient.method = img::GradientMethod::Perceptual;
        CHECK(pixel(make(g), 200, 150).r + 20 < classic);
        g.gradient.method = img::GradientMethod::Classic;
        g.gradient.midpoints = {0.25f};
        CHECK(pixel(make(g), 200, 150).r > classic + 20);
    }
    // Ombre interne : le bord haut gauche (côté lumière) s'assombrit, le centre reste
    {
        const Document d = make(defaultEffect(FxKind::InnerShadow));
        CHECK(pixel(d, 150, 76).r < 255);
        CHECK((pixel(d, 200, 150) == Rgba8{255, 128, 0, 255}));
    }
    // Biseau interne sur un calque gris : bord haut éclairé, bord bas assombri
    {
        Document d = make(defaultEffect(FxKind::BevelEmboss));
        d.layer(1).pixels.fillRect({100, 75, 200, 150}, {128, 128, 128, 255});
        CHECK(pixel(d, 200, 76).r > 128);
        CHECK(pixel(d, 200, 223).r < 128);
        CHECK(pixel(d, 200, 150).r == 128);
    }
    // Lueur interne et satin : ils changent le calque sans planter
    {
        const Document d = make(defaultEffect(FxKind::InnerGlow));
        CHECK(pixel(d, 101, 150).b > 0);
        const Document s = make(defaultEffect(FxKind::Satin));
        CHECK(!(pixel(s, 150, 100) == Rgba8{255, 128, 0, 255}));
    }
    // Opacité de fond à 0 : l'ombre reste, le calque disparaît (et l'ombre est masquée sous lui)
    {
        Document d = make(shadow);
        d.layer(1).fillOpacity = 0;
        CHECK((pixel(d, 200, 150) == Rgba8{255, 255, 255, 255}));
        CHECK(pixel(d, 302, 150).r < 200);
        // À 50 % aussi, l'ombre est masquée entièrement : l'intérieur est celui du calque sans ombre (PhotoCraft)
        d.layer(1).fillOpacity = 128;
        Document plain = d;
        plain.layer(1).uid = newLayerUid();
        plain.layer(1).style = nullptr;
        CHECK(near(pixel(d, 200, 150), pixel(plain, 200, 150)));
    }
    // Hors des tuiles du calque, la marge du style compte comme du contenu (pyramide d'affichage)
    {
        Document d(600, 600);
        d.addLayer("a");
        d.layer(0).pixels.fillRect({250, 10, 6, 6}, {0, 0, 0, 255});
        CHECK(!d.hasContent({256, 0, 256, 256}));
        LayerStyle st;
        st.items.push_back(defaultEffect(FxKind::DropShadow));
        d.layer(0).style = std::make_shared<const LayerStyle>(st);
        CHECK(d.hasContent({256, 0, 256, 256}));
    }
    // Fichier natif : le style et l'éclairage global
    {
        Document d = make(defaultEffect(FxKind::BevelEmboss));
        LayerStyle st = *d.layer(1).style;
        st.items.push_back(defaultEffect(FxKind::Satin));
        st.items[1].enabled = false;
        d.layer(1).style = std::make_shared<const LayerStyle>(st);
        d.light.angle = 45;
        const std::vector<uint8_t> bytes = encodeDocument(d);
        Document back;
        std::string error;
        CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
        CHECK(back.layer(1).style && back.layer(1).style->items.size() == 2);
        CHECK(back.layer(1).style->items[0].kind == FxKind::BevelEmboss && !back.layer(1).style->items[1].enabled);
        CHECK(back.layer(1).style->items[1].contour.name == "Gaussienne");
        CHECK(back.light.angle == 45);
    }
}

// Effets de calque mesurés par PhotoCraft depuis le premier portage (#14901, #14907, #14910, #14923, #14949, #14951,
// #17438) : calque orange x 100..299, y 75..224 sur fond blanc, une image de 400 × 300
static void testLayerStyleMeasures()
{
    const auto make = [](const Effect& e) {
        Document d(400, 300);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("orange");
        d.layer(1).pixels.fillRect({100, 75, 200, 150}, {255, 128, 0, 255});
        LayerStyle st;
        st.items.push_back(e);
        d.layer(1).style = std::make_shared<const LayerStyle>(st);
        return d;
    };
    const auto render = [](const Document& d) {
        std::vector<uint8_t> px(static_cast<size_t>(d.width()) * d.height() * 4);
        d.composite(d.bounds(), px.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
        return px;
    };
    const auto at = [](const std::vector<uint8_t>& px, int x, int y, int c = 0, int w = 400) { return static_cast<int>(px[(static_cast<size_t>(y) * w + x) * 4 + c]); };
    const auto near = [](const std::vector<int>& got, const std::vector<int>& want, int tolerance) {
        bool ok = got.size() == want.size();
        for (size_t k = 0; ok && k < got.size(); ++k) ok = std::abs(got[k] - want[k]) <= tolerance;
        if (!ok) {
            for (size_t k = 0; k < got.size(); ++k) std::fprintf(stderr, "%d (%d) ", got[k], k < want.size() ? want[k] : -1);
            std::fprintf(stderr, "\n");
        }
        return ok;
    };
    // Incrustation en dégradé noir → blanc à 90°, Classique lissé : le centre tombe sur le pixel (200, 150)
    Effect g = defaultEffect(FxKind::GradientOverlay);
    g.gradient.stops.clear();
    for (int k = 0; k <= 96; ++k) {
        const float u = static_cast<float>(k) / 96, v = -u * u * u + 1.5f * u * u + 0.5f * u;
        g.gradient.stops.push_back({u, {v, v, v}});
    }
    const auto column = [&](const Effect& e) {
        const auto px = render(make(e));
        std::vector<int> v;
        for (int y : {75, 76, 94, 112, 131, 149, 150, 168, 187, 205, 223, 224}) v.push_back(at(px, 200, y));
        return v;
    };
    const auto row = [&](const Effect& e) {
        const auto px = render(make(e));
        std::vector<int> v;
        for (int x : {100, 101, 125, 150, 175, 199, 200, 225, 250, 275, 298, 299}) v.push_back(at(px, x, 150));
        return v;
    };
    g.gradient.style = GradientType::Radial;
    CHECK(near(row(g), {255, 255, 255, 179, 76, 2, 0, 76, 179, 255, 255, 255}, 2));
    CHECK(near(column(g), {255, 253, 202, 130, 53, 2, 0, 49, 125, 199, 251, 253}, 2));
    g.gradient.style = GradientType::Angle;
    CHECK(near(row(g), {203, 203, 203, 203, 203, 203, 52, 52, 52, 52, 52, 52}, 2));
    CHECK(near(column(g), {0, 0, 0, 0, 0, 0, 52, 128, 128, 128, 128, 128}, 2));
    g.gradient.style = GradientType::Diamond;
    CHECK(near(row(g), {255, 255, 255, 182, 77, 2, 0, 77, 182, 255, 255, 255}, 2));
    CHECK(near(column(g), {255, 255, 205, 132, 54, 2, 0, 50, 128, 201, 253, 255}, 2));
    g.gradient.style = GradientType::Linear;
    g.gradient.scale = 0.5f;
    CHECK(near(column(g), {255, 255, 255, 255, 205, 132, 128, 54, 0, 0, 0, 0}, 2));
    g.gradient.scale = 0.1f;
    CHECK(near(column(g), {255, 255, 255, 255, 255, 150, 128, 0, 0, 0, 0, 0}, 2));
    // « Simuler » : la ligne plate bouge d'un niveau au plus
    Effect flat = defaultEffect(FxKind::GradientOverlay);
    flat.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
    {
        const auto plain = render(make(flat));
        flat.gradient.dither = true;
        const auto dithered = render(make(flat));
        int changed = 0, most = 0;
        for (size_t i = 0; i < plain.size(); ++i) {
            const int d = std::abs(plain[i] - dithered[i]);
            changed += d > 0;
            most = std::max(most, d);
        }
        CHECK(changed > 0 && most == 1);
        flat.gradient.dither = false;
    }
    // Le cadre aligné sur le calque : ses pixels au moins à demi opaques (carrés à 100 % et à n/255)
    const auto squares = [&](uint8_t a) {
        Document d(240, 120);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("carrés");
        d.layer(1).pixels.fillRect({20, 40, 40, 40}, {255, 128, 0, 255});
        d.layer(1).pixels.fillRect({180, 40, 40, 40}, {a, static_cast<uint8_t>(a / 2), 0, a});
        LayerStyle st;
        st.items.push_back(flat);
        st.items[0].gradient.angle = 0;
        d.layer(1).style = std::make_shared<const LayerStyle>(st);
        const auto px = render(d);
        return std::vector<int>{at(px, 20, 60, 0, 240), at(px, 40, 60, 0, 240), at(px, 59, 60, 0, 240)};
    };
    CHECK(near(squares(125), {0, 128, 249}, 2)); // 49 %
    CHECK(near(squares(128), {0, 26, 50}, 2));   // 50 %

    // Lueur interne en dégradé : il colore tout le calque, du premier arrêt au bord au dernier au centre
    Effect in = defaultEffect(FxKind::InnerGlow);
    in.blend = BlendMode::Normal;
    in.opacity = 1;
    in.size = 10;
    in.fill = FxFill::Gradient;
    in.gradient.stops = {{0.f, {0, 0, 0}}, {1.f, {1, 1, 1}}};
    {
        const auto px = render(make(in));
        CHECK(at(px, 200, 75) < 40 && at(px, 200, 150, 1) == 255 && at(px, 200, 150, 2) == 255 && at(px, 200, 74) == 255);
        for (int i = 0; i < 9; ++i) CHECK(at(px, 200, 75 + i) < at(px, 200, 76 + i));
        in.center = true;
        const auto c = render(make(in));
        CHECK(at(c, 200, 150) == 0 && at(c, 200, 75) > 200);
        in.center = false;
    }
    // Bruit 50 % : le bord mêle lueur pleine et lueur partielle
    in.fill = FxFill::Color;
    in.color = {0, 0, 0};
    in.noise = 0.5f;
    {
        const auto px = render(make(in));
        int full = 0, light = 0;
        for (int x = 110; x <= 289; ++x) {
            full += at(px, x, 75, 1) == 0;
            light += at(px, x, 75, 1) >= 30;
        }
        CHECK(full >= 45 && full <= 117 && light >= 27);
    }
    // Lueur externe au contour Gaussienne, lissée : un pixel plus loin en haut, un de moins en bas
    Effect out = defaultEffect(FxKind::OuterGlow);
    out.blend = BlendMode::Normal;
    out.opacity = 1;
    out.color = {0, 0, 0};
    out.size = 10;
    out.contour = builtinContours()[5];
    const auto ramp = [&](int y, int step) {
        const auto px = render(make(out));
        std::vector<int> v;
        for (int k = 0; k < 8; ++k) v.push_back(at(px, 200, y + k * step));
        return v;
    };
    CHECK(near(ramp(74, -1), {6, 24, 65, 128, 195, 233, 248, 252}, 3));
    out.antiAlias = true;
    CHECK(near(ramp(74, -1), {2, 17, 51, 108, 175, 223, 245, 252}, 5));
    CHECK(near(ramp(225, 1), {11, 37, 86, 153, 210, 240, 251, 254}, 5));
    // Variation : elle disperse le dégradé, pas la couverture ni une couleur unie
    Effect jit = defaultEffect(FxKind::OuterGlow);
    jit.blend = BlendMode::Normal;
    jit.opacity = 1;
    jit.size = 10;
    jit.color = {1, 0, 0};
    const auto solid = render(make(jit));
    jit.jitter = 1;
    CHECK(render(make(jit)) == solid);
    jit.fill = FxFill::Gradient;
    jit.gradient.stops = {{0.f, {1, 0, 0}}, {1.f, {0, 0, 1}}};
    {
        const auto moved = render(make(jit));
        jit.jitter = 0;
        const auto plain = render(make(jit));
        int changed = 0;
        for (int x = 110; x < 290; ++x) {
            changed += at(moved, x, 74) != at(plain, x, 74);
            CHECK(at(moved, x, 40) == 255 && at(moved, x, 40, 1) == 255);
        }
        CHECK(changed >= 60);
        jit.jitter = 1;
        jit.spread = 0.2f;
        const auto spread = render(make(jit));
        jit.jitter = 0;
        CHECK(render(make(jit)) == spread);
    }
    // Opacité de fond à 50 % : aucune ombre sous le calque, comme sans ombre
    {
        Document d = make(defaultEffect(FxKind::DropShadow)), bare = make(defaultEffect(FxKind::DropShadow));
        bare.layer(1).style = nullptr;
        d.layer(1).fillOpacity = bare.layer(1).fillOpacity = 128;
        const auto a = render(d), b = render(bare);
        for (int c = 0; c < 3; ++c) CHECK(std::abs(at(a, 200, 150, c) - at(b, 200, 150, c)) <= 1);
        CHECK(at(a, 302, 150) < 250); // à 35 %, l'ombre d'usine
    }
}

static void testGuides()
{
    Document d(100, 50);
    d.addLayer("Calque");
    d.guides = {{true, 10, std::nullopt}, {false, 20, Rgba8{255, 0, 0, 255}}};
    // Taille de l'image ×2 : les repères suivent
    resizeDocument(d, 200, 100, Resample::Bilinear);
    CHECK(d.guides[0].position == 20 && d.guides[1].position == 40);
    // Recadrage : décalés de l'origine du cadre
    cropDocument(d, {5, 10, 150, 80}, true);
    CHECK(d.guides[0].position == 15 && d.guides[1].position == 30);
    // Quart de tour horaire (150 × 80 → 80 × 150) : le repère vertical x = 15 devient horizontal y = 15, le
    // repère horizontal y = 30 devient vertical x = 80 − 30 = 50
    turnDocument(d, Turn::Rotate90Cw);
    CHECK(!d.guides[0].vertical && d.guides[0].position == 15);
    CHECK(d.guides[1].vertical && d.guides[1].position == 50);
    // Enregistrés avec leur couleur
    const std::vector<uint8_t> file = encodeDocument(d);
    Document e(1, 1);
    std::string error;
    CHECK(decodeDocument(file.data(), file.size(), e, error) && e.guides == d.guides);
    // Disposition : 2 colonnes avec une gouttière de 20 dans 100 px, marges de 10 → repères 10, 40, 60, 90 et
    // les marges haute et basse
    GuideLayout l;
    l.columns = 2;
    l.gutter = 20;
    l.top = l.left = l.bottom = l.right = 10;
    l.clear = true;
    std::string why;
    const auto layout = layoutGuides(l, {0, 0, 100, 60}, {}, why);
    CHECK(layout && layout->size() == 6);
    std::vector<double> xs;
    for (const Guide& g : *layout)
        if (g.vertical) xs.push_back(g.position);
    std::sort(xs.begin(), xs.end());
    CHECK((xs == std::vector<double>{10, 40, 60, 90}));
    // Colonnes trop larges : refus
    l.width = 50;
    CHECK(!layoutGuides(l, {0, 0, 100, 60}, {}, why) && !why.empty());
}

static void testHistoryAmend()
{
    // amend() remplace l'état courant, sans état vide ni état rétablissable
    img::Document d(2, 2);
    d.addLayer("A");
    img::History h;
    h.reset(d, "Nouveau");
    d.addLayer("B");
    h.push(d, "Nouveau calque");
    d.layer(1).color = 3;
    h.amend(d);
    CHECK(h.count() == 2 && h.index() == 1 && h.label(1) == "Nouveau calque");
    d.layer(1).color = 0;
    CHECK(h.undo(d) && h.redo(d) && d.layer(1).color == 3);
}

static void testOilPaint()
{
    // Une image unie, sans stries de poils : la couleur et l'alpha restent ; avec un bord, la taille reste
    const int w = 24, h = 16;
    img::FloatImage px(static_cast<size_t>(w * h) * 4);
    for (size_t i = 0; i < px.size(); i += 4) {
        px[i] = 0.8f;
        px[i + 1] = 0.4f;
        px[i + 2] = 0.2f;
        px[i + 3] = 1;
    }
    img::OilSpec o;
    o.bristleDetail = 0;
    img::oilPaint(px, w, h, 0, 0, o);
    CHECK(std::abs(px[(5 * w + 7) * 4] - 0.8f) < 0.01f && std::abs(px[(5 * w + 7) * 4 + 2] - 0.2f) < 0.01f && px[(5 * w + 7) * 4 + 3] == 1);
    // Moitié noire, moitié blanche : le relief change le blanc près du bord, l'alpha reste
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
            for (int c = 0; c < 3; ++c) px[static_cast<size_t>((y * w + x) * 4 + c)] = x < w / 2 ? 0.0f : 1.0f;
    img::OilSpec d;
    img::oilPaint(px, w, h, 0, 0, d);
    CHECK(px.size() == static_cast<size_t>(w * h * 4) && px[(8 * w + 20) * 4 + 3] == 1);
}

static void testExtrude()
{
    // Pyramides basées sur le niveau sur une image grise : la face du haut (éclairée) est plus claire que celle
    // du bas ; Blocs à faces pleines : la couleur de la case reste dans la face avant
    const int w = 60, h = 60;
    img::FloatImage px(static_cast<size_t>(w * h) * 4);
    for (size_t i = 0; i < px.size(); i += 4) px[i] = px[i + 1] = px[i + 2] = 0.5f, px[i + 3] = 1;
    img::FloatImage pyr = px;
    img::ExtrudeSpec e;
    e.pyramids = true;
    e.levelBased = true;
    img::extrude(pyr, w, h, e);
    const auto at = [&](const img::FloatImage& im, int x, int y) { return im[static_cast<size_t>(y * w + x) * 4]; };
    CHECK(at(pyr, 15, 3) > at(pyr, 15, 27)); // face haute plus claire que face basse dans la case 0..30
    CHECK(at(pyr, 3, 15) > at(pyr, 27, 15));
    img::FloatImage blk = px;
    img::ExtrudeSpec b;
    b.solidFront = true;
    img::extrude(blk, w, h, b);
    CHECK(std::abs(at(blk, 30, 30) - 0.5f) < 0.3f && blk[static_cast<size_t>(30 * w + 30) * 4 + 3] == 1);
}

static void testReduceNoise()
{
    // Un damier de bruit fin autour de 0,5 est lissé ; une image unie ne change pas ; un bord franc reste
    const int w = 32, h = 32;
    img::FloatImage px(static_cast<size_t>(w * h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &px[static_cast<size_t>(y * w + x) * 4];
            p[0] = p[1] = p[2] = ((x + y) % 2) ? 0.52f : 0.48f;
            p[3] = 1;
        }
    img::DenoiseSpec d;
    d.sharpen = 0;
    img::reduceNoise(px, w, h, 0, 0, d);
    CHECK(std::abs(px[static_cast<size_t>(16 * w + 16) * 4] - 0.5f) < 0.012f);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &px[static_cast<size_t>(y * w + x) * 4];
            p[0] = p[1] = p[2] = x < 16 ? 0.1f : 0.9f;
        }
    img::reduceNoise(px, w, h, 0, 0, d);
    CHECK(px[static_cast<size_t>(10 * w + 12) * 4] < 0.15f && px[static_cast<size_t>(10 * w + 19) * 4] > 0.85f);
}

static void testLensFlare()
{
    // Sur du noir, le halo éclaire autour de son centre et beaucoup moins loin de lui ; les quatre objectifs
    // donnent de la lumière ; l'alpha ne change pas
    const int w = 400, h = 300;
    for (int lens = 0; lens < 4; ++lens) {
        img::FloatImage px(static_cast<size_t>(w * h) * 4, 0.0f);
        for (size_t i = 3; i < px.size(); i += 4) px[i] = 1;
        img::lensFlare(px, w, h, 100, 0.25f, 0.25f, static_cast<img::FlareLens>(lens));
        const auto lum = [&](int x, int y) { const float* p = &px[static_cast<size_t>(y * w + x) * 4]; return p[0] + p[1] + p[2]; };
        CHECK(lum(100, 75) > 1.5f);
        CHECK(lum(100, 75) > lum(390, 290) + 1);
        CHECK(px[static_cast<size_t>(10 * w + 10) * 4 + 3] == 1);
    }
}

static void testShapeBlur()
{
    // Un point blanc sur du noir, flouté par un carré plein de rayon 5 : un carré gris uniforme de 11 px
    const int w = 41, h = 41;
    img::FloatImage px(static_cast<size_t>(w * h) * 4, 0.0f);
    for (size_t i = 3; i < px.size(); i += 4) px[i] = 1;
    px[static_cast<size_t>(20 * w + 20) * 4] = 1;
    const img::Path square = *img::parseShape("M 0 0 L 100 0 L 100 100 L 0 100 Z");
    img::shapeBlur(px, w, h, 5, square);
    const auto at = [&](int x, int y) { return px[static_cast<size_t>(y * w + x) * 4]; };
    CHECK(std::abs(at(20, 20) - 1.0f / 121) < 1e-4f);
    CHECK(std::abs(at(15, 25) - 1.0f / 121) < 1e-4f);
    CHECK(at(14, 20) == 0 && at(26, 20) == 0);
    // Un anneau : le centre du noyau est vide, le point ne se retrouve pas sur lui-même
    img::FloatImage q(static_cast<size_t>(w * h) * 4, 0.0f);
    for (size_t i = 3; i < q.size(); i += 4) q[i] = 1;
    q[static_cast<size_t>(20 * w + 20) * 4] = 1;
    img::shapeBlur(q, w, h, 10, *img::parseShape("O 50 50 50 ! O 50 50 32"));
    CHECK(q[static_cast<size_t>(20 * w + 20) * 4] == 0 && q[static_cast<size_t>(20 * w + 29) * 4] > 0);
}

static void testLightingEffects()
{
    // Spot par défaut sur du gris : clair sous la lumière visée, sombre loin du cône (ambiance seule)
    const int w = 200, h = 150;
    img::FloatImage px(static_cast<size_t>(w * h) * 4, 0.5f);
    for (size_t i = 3; i < px.size(); i += 4) px[i] = 1;
    img::LightingSpec spec;
    img::lightingEffects(px, w, h, spec);
    const auto at = [&](int x, int y) { return px[static_cast<size_t>(y * w + x) * 4]; };
    CHECK(at(100, 82) > 0.4f);
    CHECK(at(100, 82) > at(199, 149) + 0.2f);
    CHECK(std::abs(at(0, 149) - 0.5f * 0.04f) < 0.01f); // hors du cône : l'ambiance seule (8 → 0,04)
    // Lumière infinie verticale, intensité 50 : 0,5 × (0,04 + 1) plus le reflet
    img::FloatImage q(static_cast<size_t>(w * h) * 4, 0.5f);
    img::LightingSpec inf;
    inf.lights[0].kind = img::LightSpec::Kind::Infinite;
    inf.lights[0].elevation = 90;
    inf.lights[0].intensity = 50;
    img::lightingEffects(q, w, h, inf);
    CHECK(std::abs(q[static_cast<size_t>(10 * w + 10) * 4] - (0.5f * 1.04f + 0.35f * 0.75f)) < 0.01f); // reflet 0,35 (brillance 0), à moitié métallique
}

static void testBlurGallery()
{
    // Rayures verticales noires et blanches de 2 px : le flou les ramène vers le gris là où il agit
    const int w = 120, h = 80;
    const auto stripes = [&] {
        img::FloatImage px(static_cast<size_t>(w * h) * 4);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                float* p = &px[static_cast<size_t>(y * w + x) * 4];
                p[0] = p[1] = p[2] = (x / 2) % 2 ? 1.0f : 0.0f;
                p[3] = 1;
            }
        return px;
    };
    const auto grey = [&](const img::FloatImage& px, int x, int y) { return std::abs(px[static_cast<size_t>(y * w + x) * 4] - 0.5f) < 0.15f; };
    const auto blurred = [&](const img::FloatImage& px, int x, int y) {
        const float v = px[static_cast<size_t>(y * w + x) * 4];
        return v > 0.15f && v < 0.85f;
    };
    const auto sharp = [&](const img::FloatImage& px, int x, int y) {
        const float v = px[static_cast<size_t>(y * w + x) * 4];
        return v < 0.02f || v > 0.98f;
    };
    // Inclinaison-Décalage horizontal au centre : net au milieu, flou en haut et en bas
    img::FloatImage t = stripes();
    img::tiltShift(t, w, h, 15, 0.5f, 0.5f, 0, 0.1f, 0.15f);
    CHECK(sharp(t, 60, 40) && grey(t, 60, 2) && grey(t, 60, 77));
    // Diaphragme : net au centre de l'ellipse, flou dans les coins
    img::FloatImage i = stripes();
    img::irisBlur(i, w, h, {img::IrisPin{}});
    CHECK(sharp(i, 60, 40) && grey(i, 10, 40));
    // Champ : une épingle à 0 à gauche, une à 15 à droite
    img::FloatImage f = stripes();
    img::fieldBlur(f, w, h, {img::FieldPin{0.05f, 0.5f, 0}, img::FieldPin{0.95f, 0.5f, 15}});
    CHECK(sharp(f, 6, 40) && blurred(f, 114, 40) && blurred(f, 115, 40));
    // Rotation : hors de l'ellipse rien ne change ; en bas du cercle les rayures verticales sont mêlées
    img::FloatImage s = stripes();
    img::spinBlur(s, w, h, {img::SpinPin{0.5f, 0.5f, 0.3f, 0.3f, 0, 60}});
    CHECK(sharp(s, 2, 2) && grey(s, 60, 60));
    // Tracé horizontal : les rayures verticales se mêlent ; vitesse nulle : rien ne change
    img::FloatImage p = stripes();
    img::pathBlur(p, w, h, {img::BlurPath{}});
    CHECK(grey(p, 60, 40));
    img::FloatImage q = stripes();
    img::BlurPath still;
    still.speed = 0;
    img::pathBlur(q, w, h, {still});
    CHECK(sharp(q, 60, 40));
}

static void testLensBlur()
{
    // Un point blanc sur du noir, carré (4 lames) de rayon 4 : une tache carrée ; avec une carte de profondeur
    // à la distance focale, rien ne change
    const int w = 31, h = 31;
    img::FloatImage px(static_cast<size_t>(w * h) * 4, 0.0f);
    for (size_t i = 3; i < px.size(); i += 4) px[i] = 1;
    px[static_cast<size_t>(15 * w + 15) * 4] = 1;
    const img::FloatImage orig = px;
    img::LensSpec l;
    l.radius = 4;
    l.blades = 4;
    l.rotation = 45; // côtés droits
    img::lensBlur(px, w, h, 0, 0, l);
    const auto at = [&](const img::FloatImage& im, int x, int y) { return im[static_cast<size_t>(y * w + x) * 4]; };
    CHECK(at(px, 15, 15) > 0 && at(px, 15, 15) < 0.1f && at(px, 17, 17) == at(px, 15, 15) && at(px, 21, 15) == 0);
    img::FloatImage q = orig;
    std::vector<float> depth(static_cast<size_t>(w * h), 0.0f);
    img::LensSpec m;
    m.depth = img::LensSpec::Depth::Map;
    img::lensBlur(q, w, h, 0, 0, m, &depth);
    CHECK(at(q, 15, 15) == 1 && at(q, 16, 15) == 0);
}

// Un document d'un format donné : un calque uni par couleur native (couleurs puis alpha), sur ses w × h pixels
static Document exactDocument(PixelFormat f, const std::vector<std::vector<float>>& layers, int w = 8, int h = 8)
{
    Document d(w, h);
    d.color.format = f;
    for (size_t k = 0; k < layers.size(); ++k) {
        d.addLayer("c" + std::to_string(k));
        std::vector<float> px;
        for (int i = 0; i < w * h; ++i) px.insert(px.end(), layers[k].begin(), layers[k].end());
        writeNative(d.layer(static_cast<int>(k)).pixels, d.color, d.bounds(), px.data());
    }
    return d;
}

// Les valeurs exactes d'un pixel du document
static std::array<float, 5> exactAt(const Plane& l, const DocumentColor& c, int x, int y)
{
    std::array<float, 5> px{};
    readNative(l.pixels, c, {x - l.x, y - l.y, 1, 1}, px.data());
    return px;
}

static bool near(float a, float b, float tol = 2e-5f) { return std::abs(a - b) <= tol; }

// Image › Recouvrement : cyan à gauche, magenta à droite ; au bord, chaque encre passe sous l'autre de width pixels,
// le papier et l'alpha ne bougent pas (le test de PhotoCraft)
// Edition › Remplissage d'après le contenu… (cas des tests de PhotoCraft, crates/algo/src/content_aware/tests.rs)
static void testVariables()
{
    using namespace img;
    // Découpe CSV (cas de PhotoCraft)
    using V = std::vector<std::string>;
    CHECK(splitCsv(R"(" Title ", Badge ," Sp ")", ',') == (V{" Title ", "Badge", " Sp "}));
    CHECK(splitCsv("\t a \t,b", ',') == (V{"\t a \t", "b"}));
    CHECK(splitCsv(R"(Title, "Hello, world" , "Badge" )", ',') == (V{"Title", "Hello, world", "Badge"}));
    CHECK(splitCsv(R"(  " a "  ,  "b")", ',') == (V{" a ", "b"}));
    CHECK(splitCsv(R"("Hello" world)", ',') == (V{"Hello world"}));
    CHECK(splitCsv(R"(Joe "JJ" Smith, x)", ',') == (V{"Joe JJ Smith", "x"}));
    CHECK(splitCsv(R"("a" "b"  ,c)", ',') == (V{"a b", "c"}));
    CHECK(splitCsv(R"("Hello" true)", ' ') == (V{"Hello", "true"}));
    CHECK(splitCsv(R"("a ""q"" b",c)", ',') == (V{"a \"q\" b", "c"}));

    // Codages
    {
        std::string t, e;
        CHECK(decodeDataSets({0xEF, 0xBB, 0xBF, 'a', 0xC3, 0xA9}, DataEncoding::Automatic, t, e) && t == "a\xC3\xA9");
        CHECK(decodeDataSets({'a', 0xE9}, DataEncoding::Automatic, t, e) && t == "a\xC3\xA9"); // Latin 1
        CHECK(decodeDataSets({0xFF, 0xFE, 'a', 0, 0xE9, 0}, DataEncoding::Automatic, t, e) && t == "a\xC3\xA9");
        CHECK(decodeDataSets({0x8E}, DataEncoding::MacRoman, t, e) && t == "\xC3\xA9");
        CHECK(!decodeDataSets({'a', 0xE9}, DataEncoding::Utf8, t, e) && !e.empty());
        CHECK(!decodeDataSets({'a'}, DataEncoding::Utf16, t, e));
        CHECK(!decodeDataSets({'a'}, DataEncoding::Cjk, t, e));
    }

    // Importation
    Variables vars;
    vars.defs = {{"Title", 1, VarKind::Text}, {"Badge", 2, VarKind::Visibility}, {"Photo", 3, VarKind::Pixels}};
    std::vector<DataSet> sets;
    DataImportProblem pb{};
    using K = DataImportProblem::Kind;
    CHECK(readDataSets(vars, "Title,Badge,Photo\nAlpha,true,a.png\r\n\"B, c\",FALSE,b.png\n\n", {}, sets, pb));
    CHECK(sets.size() == 2 && sets[0].name == "Ensemble de données 1" && sets[1].name == "Ensemble de données 2");
    CHECK(sets[0].get("Title")->text == "Alpha" && sets[0].get("Badge")->visible && sets[0].get("Photo")->text == "a.png");
    CHECK(sets[1].get("Title")->text == "B, c" && !sets[1].get("Badge")->visible);
    // Tabulations ; colonne des noms « DataSet » ; noms d'après la première colonne
    CHECK(readDataSets(vars, "DataSet\tTitle\tBadge\tPhoto\nUn\tA\ttrue\tp\nDeux\tB\tfalse\tq\n", {true, true, 0}, sets, pb));
    CHECK(sets.size() == 2 && sets[0].name == "Un" && sets[1].name == "Deux" && sets[0].get("Title")->text == "A");
    CHECK(readDataSets(vars, "DataSet\tTitle\tBadge\tPhoto\nUn\tA\ttrue\tp\n", {}, sets, pb) && sets[0].name == "Ensemble de données 1");
    // Ajout : la numérotation continue, un nom déjà pris revient à « Ensemble de données N »
    vars.dataSets = {{"Un", {}}, {"Deux", {}}};
    CHECK(readDataSets(vars, "DataSet,Title,Badge,Photo\nUn,A,true,p\nTrois,B,true,q\n", {false, true, 0}, sets, pb));
    CHECK(sets.size() == 2 && sets[0].name == "Ensemble de données 3" && sets[1].name == "Trois");
    vars.dataSets.clear();
    // Refus
    CHECK(!readDataSets(vars, " \n\n", {}, sets, pb) && pb.kind == K::EmptyFile);
    CHECK(!readDataSets(vars, "Title,Badge\nA,true\n", {}, sets, pb) && pb.kind == K::TooFewNames);
    CHECK(!readDataSets(vars, "Title,Badge,Photo,X\n", {}, sets, pb) && pb.kind == K::TooManyNames);
    CHECK(!readDataSets(vars, "Title,Badge,title\n", {}, sets, pb) && pb.kind == K::UnknownName && pb.name == "title");
    CHECK(!readDataSets(vars, "Title,Badge,Badge\n", {}, sets, pb) && pb.kind == K::DuplicateName && pb.name == "Badge");
    CHECK(!readDataSets(vars, "Title,Badge,Photo\nA,true,p\nB,,q\n", {}, sets, pb) && pb.kind == K::MissingValue && pb.set == 2);
    CHECK(!readDataSets(vars, "Title,Badge,Photo\nA,true,p,x\n", {}, sets, pb) && pb.kind == K::ExtraValues && pb.set == 1);
    CHECK(!readDataSets(vars, "Title,Badge,Photo\nA,true\n", {}, sets, pb) && pb.kind == K::MissingValue);
    CHECK(!readDataSets(vars, "Title,Badge,Photo\n,\n", {}, sets, pb) && pb.kind == K::MissingValue); // ligne de valeurs vides

    // Noms des fichiers exportés (cas de PhotoCraft)
    {
        const auto exported = [](std::vector<std::string> names, std::string pattern, bool unix = false) {
            Variables v;
            for (auto& n : names) v.dataSets.push_back({n, {}});
            std::vector<std::string> out;
            std::pair<std::string, std::string> clash;
            if (!dataSetFileNames(v, "trail-map.psd", {pattern, false, unix}, out, clash)) return std::vector<std::string>{"!" + clash.first + "|" + clash.second};
            return out;
        };
        CHECK(exported({"Route 1", "Route 2"}, "{document}_{name}") == (V{"trail-map_Route 1.psd", "trail-map_Route 2.psd"}));
        CHECK(exported({R"(Mid/Year:Sale*?"<>|x\y)"}, "{name}") == (V{R"(Mid_Year-Sale--'()_x_y.psd)"}));
        CHECK(exported({"Lake"}, R"(v:2*?"<>|-{name})") == (V{R"(v-2--'()_-Lake.psd)"}));
        CHECK(exported({"Ash", "Birch"}, "row-{index}") == (V{"row-001.psd", "row-002.psd"}));
        CHECK(exported({"../up", "nul"}, "{name}") == (V{".._up.psd", "nul_.psd"}));
        CHECK(exported({"..."}, "{name}") == (V{"_.psd"}));
        CHECK(exported({"{number}", "1"}, "{name}") == (V{"{number}.psd", "1.psd"}));
        CHECK(exported({"A b", "C"}, "{name}", true) == (V{"A-b.psd", "C.psd"}));
        std::vector<std::string> eleven;
        for (int i = 0; i < 11; ++i) eleven.push_back("s" + std::to_string(i));
        CHECK(exported(eleven, "{paddedNumber}")[0] == "01.psd" && exported(eleven, "{number}")[1] == "2.psd");
        CHECK(exported({"A", "a"}, "{name}") == (V{"!A|a"})); // même fichier, sans tenir compte de la casse
        CHECK(exported({"x"}, "{document}/{name}")[0] == "trail-map/x.psd");
        Variables v;
        v.dataSets = {{"x", {}}};
        std::vector<std::string> out;
        std::pair<std::string, std::string> clash;
        CHECK(dataSetFileNames(v, "d.psd", {"{name}", true, false}, out, clash) && out[0] == "x.PSD");
    }

    // Application : visibilité, texte (style du premier caractère), pixels
    Document doc(100, 80);
    const int bg = doc.addLayer("Fond");
    doc.layer(bg).pixels.fillRect({0, 0, 100, 80}, {255, 255, 255, 255});
    const int px = doc.addLayer("Photo");
    doc.layer(px).pixels.fillRect({20, 10, 40, 20}, {255, 0, 0, 255}); // cadre 20,10 40×20
    const int tx = doc.addLayer("Titre");
    {
        TextContent t;
        t.text = "Ancien";
        t.size = 20;
        CharRun r;
        r.start = 2;
        r.style = t;
        r.style.size = 40;
        t.runs = {r};
        doc.layer(tx).text = std::make_shared<const TextContent>(t);
    }
    Variables v;
    v.defs = {{"Titre", doc.layer(tx).uid, VarKind::Text}, {"Vu", doc.layer(px).uid, VarKind::Visibility}, {"Img", doc.layer(px).uid, VarKind::Pixels, PixelMethod::Fit, 4, false}};
    // Image de remplacement 10 × 10 bleue
    auto blue = std::make_shared<Document>(10, 10);
    blue->layer(blue->addLayer("b")).pixels.fillRect({0, 0, 10, 10}, {0, 0, 255, 255});
    int loads = 0;
    const ImageLoader load = [&](const std::string& path) {
        ++loads;
        LoadedImage got;
        if (path == "bleu.png") got.doc = blue;
        else got.missing = path != "abime.png";
        return got;
    };
    DataSet set{"Un", {{"Titre", VarKind::Text, true, "Nouveau"}, {"Vu", VarKind::Visibility, false, {}}, {"Img", VarKind::Pixels, true, "bleu.png"}}};
    std::vector<int> changed;
    std::string bad;
    {
        Document d = doc;
        CHECK(applyDataSet(d, v, set, load, changed, bad) == ApplyResult::Applied);
        CHECK(d.layer(tx).text->text == "Nouveau" && d.layer(tx).text->runs.empty() && d.layer(tx).text->size == 20);
        CHECK(changed == std::vector<int>{tx});
        CHECK(!d.layer(px).visible);
        // Adapter, centré : 20 × 20 au milieu du cadre 40 × 20
        CHECK(contentBounds(d.layer(px)) == (Rect{30, 10, 20, 20}));
        CHECK(d.layer(px).pixelAt(40, 20) == (Rgba8{0, 0, 255, 255}));
    }
    // Remplir, en haut à gauche, écrêté au cadre
    {
        Variables w = v;
        w.defs[2].method = PixelMethod::Fill;
        w.defs[2].align = 0;
        w.defs[2].clip = true;
        Document d = doc;
        CHECK(applyDataSet(d, w, set, load, changed, bad) == ApplyResult::Applied);
        CHECK(contentBounds(d.layer(px)) == (Rect{20, 10, 40, 20}));
        w.defs[2].clip = false;
        d = doc;
        CHECK(applyDataSet(d, w, set, load, changed, bad) == ApplyResult::Applied);
        CHECK(contentBounds(d.layer(px)) == (Rect{20, 10, 40, 40}));
        // Conformer : étiré au cadre ; Tel quel, en bas à droite
        w.defs[2].method = PixelMethod::Conform;
        d = doc;
        CHECK(applyDataSet(d, w, set, load, changed, bad) == ApplyResult::Applied && contentBounds(d.layer(px)) == (Rect{20, 10, 40, 20}));
        w.defs[2].method = PixelMethod::AsIs;
        w.defs[2].align = 8;
        d = doc;
        CHECK(applyDataSet(d, w, set, load, changed, bad) == ApplyResult::Applied && contentBounds(d.layer(px)) == (Rect{50, 20, 10, 10}));
    }
    // Un fichier qui manque, ou abîmé, ou un texte verrouillé : rien n'est appliqué
    {
        Document d = doc;
        DataSet miss = set;
        miss.values[2].text = "absent.png";
        CHECK(applyDataSet(d, v, miss, load, changed, bad) == ApplyResult::MissingFile && bad == "absent.png");
        CHECK(d.layer(tx).text->text == "Ancien" && d.layer(px).visible);
        miss.values[2].text = "abime.png";
        CHECK(applyDataSet(d, v, miss, load, changed, bad) == ApplyResult::BadFile);
        d.layer(tx).locks = LockAll;
        CHECK(applyDataSet(d, v, set, load, changed, bad) == ApplyResult::LockedText);
        CHECK(d.layer(px).visible && d.layer(tx).text->text == "Ancien");
        // Verrouillé, sans texte dans l'ensemble : la visibilité s'applique
        DataSet vis{"V", {{"Vu", VarKind::Visibility, false, {}}}};
        CHECK(applyDataSet(d, v, vis, load, changed, bad) == ApplyResult::Applied && !d.layer(px).visible);
        // Une valeur d'un autre type que sa variable est ignorée
        DataSet odd{"O", {{"Vu", VarKind::Text, true, "x"}}};
        d.layer(px).visible = true;
        CHECK(applyDataSet(d, v, odd, load, changed, bad) == ApplyResult::Applied && d.layer(px).visible);
    }
    // Enregistré dans le fichier : les calques par leur rang
    {
        Document d = doc;
        d.variables = v;
        d.variables.dataSets = {set};
        d.variables.active = 0;
        const std::vector<uint8_t> bytes = encodeDocument(d);
        Document back;
        std::string error;
        CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
        CHECK(back.variables.defs.size() == 3 && back.variables.dataSets == d.variables.dataSets && back.variables.active == 0);
        CHECK(back.variables.defs[0].layer == back.layer(tx).uid && back.variables.defs[2].layer == back.layer(px).uid);
        CHECK(back.variables.defs[2].kind == VarKind::Pixels && back.variables.defs[2].align == 4);
        // La variable d'un calque supprimé n'est pas écrite
        d.removeLayer(tx);
        const std::vector<uint8_t> less = encodeDocument(d);
        CHECK(decodeDocument(less.data(), less.size(), back, error) && back.variables.defs.size() == 2);
    }
    // Dans l'historique
    {
        Document d = doc;
        History h;
        h.reset(d, "Ouvrir");
        d.variables = v;
        h.push(d, "Importer");
        h.undo(d);
        CHECK(d.variables.empty());
        h.redo(d);
        CHECK(d.variables == v);
    }
}

static void testMatchFont()
{
    using namespace img::matchfont;
    const auto fill = [](Coverage& c, int x0, int x1, int y0, int y1) {
        for (int y = y0; y < y1; ++y)
            for (int x = x0; x < x1; ++x) c.ink[static_cast<size_t>(y * c.width + x)] = 1;
    };
    const auto blank = [](int w, int h) { return Coverage{w, h, std::vector<float>(static_cast<size_t>(w * h), 0.0f)}; };
    // Une bande de points (3 rangées au-dessus de traits de 12, 2 rangées d'écart) reste avec ses traits, qu'une lettre
    // plus haute franchisse l'écart ou non
    const auto dotted = [&](bool tall) {
        Coverage c = blank(40, 20);
        for (int x : {5, 12}) {
            fill(c, x, x + 3, 2, 5);
            fill(c, x, x + 3, 7, 19);
        }
        if (tall) fill(c, 25, 28, 2, 19);
        return c;
    };
    {
        const auto alone = glyphsOf(dotted(false), 0.7f, 0.25f), beside = glyphsOf(dotted(true), 0.7f, 0.25f);
        CHECK(alone.size() == 2 && beside.size() == 3);
        for (size_t i = 0; i < alone.size() && i < beside.size(); ++i) CHECK(alone[i].cells == beside[i].cells);
    }
    // Un i étroit : un point de 5 × 8 au-dessus d'un trait de 4 × 36
    const auto narrow = [&](bool tall) {
        Coverage c = blank(30, 54);
        fill(c, 5, 10, 2, 10);
        fill(c, 5, 9, 15, 51);
        if (tall) fill(c, 20, 24, 2, 51);
        return c;
    };
    {
        const auto alone = glyphsOf(narrow(false), 0.7f, 0.25f), beside = glyphsOf(narrow(true), 0.7f, 0.25f);
        CHECK(alone.size() == 1 && beside.size() == 2);
        CHECK(!alone.empty() && !beside.empty() && alone[0].cells == beside[0].cells);
    }
    // Une ligne plus petite au-dessus ne change pas les glyphes de dessous
    const auto stems = [&](bool small) {
        Coverage c = blank(20, 56);
        if (small) fill(c, 5, 8, 0, 12);
        fill(c, 5, 12, 24, 54);
        return c;
    };
    {
        const auto with = glyphsOf(stems(true), 0.7f, 0.25f), alone = glyphsOf(stems(false), 0.7f, 0.25f);
        CHECK(with.size() == alone.size() && !alone.empty() && with[0].cells == alone[0].cells);
    }
    // Couverture : encre sombre sur fond clair, ou claire sur fond sombre (la classe la plus petite) ; sans contraste, rien
    {
        std::vector<float> lum(100, 0.9f);
        for (int i = 0; i < 20; ++i) lum[static_cast<size_t>(i)] = 0.1f;
        Coverage c;
        CHECK(toCoverage(10, 10, lum, c));
        CHECK(c.ink[0] > 0.99f && c.ink[50] < 0.01f);
        for (float& v : lum) v = 1 - v;
        CHECK(toCoverage(10, 10, lum, c));
        CHECK(c.ink[0] > 0.99f && c.ink[50] < 0.01f);
        CHECK(!toCoverage(10, 10, std::vector<float>(100, 0.5f), c));
        std::vector<float> faint(100, 0.5f);
        faint[0] = 0.6f;
        CHECK(!toCoverage(10, 10, faint, c));
    }
    CHECK(std::abs(overWhite(0, 0, 0, 0) - 1) < 1e-6f && std::abs(overWhite(0, 0, 0, 1)) < 1e-6f);
    // Score : un glyphe identique vaut 0 ; sans glyphe, l'infini ; le cinquième le moins bon est laissé
    {
        const auto g = glyphsOf(dotted(true), 0.7f, 0.25f);
        CHECK(distance(g[0], g[0]) == 0);
        CHECK(std::isinf(score(g, {})));
        CHECK(score(g, g) == 0);
        CHECK(score({g[0]}, {g[2]}) > 0);
        // 5 glyphes : les 4 meilleurs comptent ; le cinquième, sans pareil, est écarté
        const std::vector<Glyph> sample{g[0], g[0], g[0], g[0], g[2]};
        CHECK(score(sample, {g[0]}) == 0);
    }
    // Échantillon : 48 glyphes au plus, répartis sur la ligne
    {
        Coverage c = blank(200 * 6, 20);
        for (int i = 0; i < 200; ++i) fill(c, i * 6, i * 6 + 3, 2, 18);
        CHECK(glyphsOf(c, 0.7f, 0.25f).size() == 200);
        CHECK(sampleGlyphs(c).size() == kMaxGlyphs);
        CHECK(sampleGlyphs(blank(10, 10)).empty());
    }
}

static void testContentAwareFillWorkspace()
{
    using namespace img;
    // Niveaux de l'adaptation
    CHECK(colorLevel(ColorAdaptation::None).none());
    CHECK(colorLevel(ColorAdaptation::VeryHigh).gainHi == 1.5f && colorLevel(ColorAdaptation::High).bias == 0.08f);
    CHECK((rotationLevel(RotationAdaptation::Full) == std::vector<float>{90, 180, 270}) && rotationLevel(RotationAdaptation::None).empty());
    CHECK(defaultSamplingBrush({0, 0, 50, 50}) == 20 && defaultSamplingBrush({0, 0, 100, 100}) == 40);
    // Traits de la Brosse d'échantillonnage : les pixels de leur chemin ; un masque d'une autre taille n'est pas touché
    {
        const Rect area{10, 20, 40, 20};
        const int w = 40, h = 20;
        const std::vector<SamplingStroke> strokes{{true, 6, {{12, 25}, {40, 25}, {45, 35}}}, {false, 3, {{30, 25}}}, {true, 2, {}}};
        std::vector<uint8_t> mask(static_cast<size_t>(w) * h, 0);
        paintStrokes(mask, area, strokes);
        CHECK(mask[5 * w + 10] && !mask[5 * w + 20]); // ajouté le long du chemin, ôté sous la touche qui soustrait
        std::vector<uint8_t> shorter(7, 0);
        paintStrokes(shorter, area, strokes);
        CHECK(std::none_of(shorter.begin(), shorter.end(), [](uint8_t v) { return v != 0; }));
        CHECK((strokes[0].bounds() == Rect{9, 22, 40, 17}));
    }
    // Lasso et Dilater, Contracter
    {
        const std::vector<uint8_t> tri = polygonMask({0, 0, 10, 10}, {{0, 0}, {10, 0}, {0, 10}});
        CHECK(tri[0] && tri[8] && !tri[9 * 10 + 9] && !tri[5 * 10 + 6]);
        std::vector<uint8_t> dot(25, 0);
        dot[12] = 1;
        const std::vector<uint8_t> grown = growMask(dot, 5, 5, 1);
        CHECK(std::count(grown.begin(), grown.end(), 1) == 5);
        const std::vector<uint8_t> shrunk = growMask(grown, 5, 5, -1);
        CHECK(std::count(shrunk.begin(), shrunk.end(), 1) == 1);
    }
    // Le remplissage ne change que le trou, avec la texture d'autour (des bandes, pas une moyenne plate)
    const auto stripes = [](int w, int h, std::vector<float>& img, std::vector<uint8_t>& hole) {
        img.resize(static_cast<size_t>(w) * h);
        hole.resize(img.size());
        for (int i = 0; i < w * h; ++i) {
            img[static_cast<size_t>(i)] = (i % w) % 6 < 3 ? 0.2f : 0.8f;
            hole[static_cast<size_t>(i)] = std::abs(i % w - w / 2) < 4 && std::abs(i / w - h / 2) < 4;
        }
    };
    {
        std::vector<float> img;
        std::vector<uint8_t> hole;
        stripes(48, 32, img, hole);
        ContentFillOptions o;
        o.fit = {};
        const std::vector<float> out = contentFill(48, 32, 1, img, hole, std::vector<uint8_t>(img.size(), 1), o);
        bool same = true, dark = false, bright = false;
        for (size_t i = 0; i < img.size(); ++i) {
            if (!hole[i]) same = same && out[i] == img[i];
            else dark |= out[i] < 0.35f, bright |= out[i] > 0.65f;
        }
        CHECK(same && dark && bright);
    }
    // La zone d'échantillonnage limite les sources : seulement la moitié claire, le trou devient clair
    {
        const int w = 40, h = 20;
        std::vector<float> img(static_cast<size_t>(w) * h);
        std::vector<uint8_t> hole(img.size()), right(img.size());
        for (int i = 0; i < w * h; ++i) {
            img[static_cast<size_t>(i)] = i % w < 20 ? 0.1f : 0.9f;
            hole[static_cast<size_t>(i)] = i % w >= 16 && i % w < 24 && i / w >= 6 && i / w < 14;
            right[static_cast<size_t>(i)] = i % w >= 24;
        }
        ContentFillOptions o;
        o.fit = {};
        const std::vector<float> out = contentFill(w, h, 1, img, hole, right, o);
        float mean = 0;
        for (size_t i = 0; i < img.size(); ++i)
            if (hole[i]) mean += out[i] / 64;
        CHECK(mean > 0.8f);
        // Rien à recopier : une membrane, sans planter
        const std::vector<float> flat = contentFill(w, h, 1, img, hole, std::vector<uint8_t>(img.size(), 0), o);
        CHECK(flat.size() == img.size() && std::all_of(flat.begin(), flat.end(), [](float v) { return std::isfinite(v); }));
    }
    // Rotation, échelle et miroir : déterministes, dans les limites
    {
        const int w = 32, h = 24;
        std::vector<float> g;
        std::vector<uint8_t> hole;
        stripes(w, h, g, hole);
        std::vector<float> rgb;
        for (float v : g) rgb.insert(rgb.end(), {v, v * 0.5f, 1 - v});
        ContentFillOptions o;
        o.fit = colorLevel(ColorAdaptation::High);
        o.rotations = rotationLevel(RotationAdaptation::Low);
        o.scale = o.mirror = true;
        o.seed = 7;
        const std::vector<uint8_t> all(hole.size(), 1);
        const std::vector<float> a = contentFill(w, h, 3, rgb, hole, all, o), b = contentFill(w, h, 3, rgb, hole, all, o);
        CHECK(a == b && a.size() == rgb.size() && std::all_of(a.begin(), a.end(), [](float v) { return std::isfinite(v) && v >= 0 && v <= 1; }));
        std::atomic<bool> stop{true};
        CHECK(contentFill(w, h, 3, rgb, hole, all, o, &stop).empty()); // annulé
    }
    // Adaptation des couleurs sur une rampe : le remplissage suit la rampe
    {
        const int w = 40, h = 20;
        std::vector<float> img(static_cast<size_t>(w) * h);
        std::vector<uint8_t> hole(img.size());
        for (int i = 0; i < w * h; ++i) {
            img[static_cast<size_t>(i)] = static_cast<float>(i % w) / w;
            hole[static_cast<size_t>(i)] = i % w >= 14 && i % w < 26 && i / w >= 5 && i / w < 15;
        }
        ContentFillOptions o;
        o.fit = colorLevel(ColorAdaptation::VeryHigh);
        const std::vector<float> out = contentFill(w, h, 1, img, hole, std::vector<uint8_t>(img.size(), 1), o);
        float err = 0;
        for (size_t i = 0; i < img.size(); ++i)
            if (hole[i]) err += std::abs(out[i] - img[i]) / 120;
        CHECK(err < 0.12f);
    }
    // Zone Automatique : le côté sombre de l'entourage, pas le côté clair ; une bande claire est laissée, pas ce qui est au-delà
    {
        const int w = 200, h = 200;
        std::vector<float> tex(static_cast<size_t>(w) * h * 3);
        uint64_t z = 3;
        for (float& v : tex) {
            z = z * 6364136223846793005ull + 1442695040888963407ull;
            v = 0.2f + 0.6f * (static_cast<float>(z >> 40) / static_cast<float>(1ull << 24));
        }
        for (bool band : {false, true}) {
            std::vector<float> img(tex.size());
            for (size_t i = 0; i < img.size(); ++i) {
                const int x = static_cast<int>((i / 3) % w);
                const float shade = band ? (x >= 130 && x < 150 ? 0.55f : 0.35f) : (x < 135 ? 0.35f : 0.55f);
                img[i] = shade + (tex[i] - 0.5f) * 0.1f;
            }
            std::vector<uint8_t> hole(static_cast<size_t>(w) * h);
            for (int i = 0; i < w * h; ++i) hole[static_cast<size_t>(i)] = i % w >= 75 && i % w < 125 && i / w >= 75 && i / w < 125;
            const std::vector<uint8_t> area = autoSampling(w, h, 3, img, hole);
            const auto frac = [&](int x0, int x1) {
                int n = 0, k = 0;
                for (int i = 0; i < w * h; ++i)
                    if (i % w >= x0 && i % w < x1 && !hole[static_cast<size_t>(i)]) ++n, k += area[static_cast<size_t>(i)];
                return static_cast<float>(k) / static_cast<float>(n);
            };
            bool never = true;
            for (size_t i = 0; i < hole.size(); ++i) never = never && !(hole[i] && area[i]);
            CHECK(never && frac(0, 125) > 0.95f);
            if (band) CHECK(frac(133, 147) < 0.05f && frac(155, 200) > 0.9f);
            else CHECK(frac(140, 200) < 0.05f);
        }
    }
    // Le plan : sélection, Lasso, zone Rectangulaire, traits, transparence exclue
    {
        Plane layer;
        layer.pixels.fillRect({0, 0, 300, 200}, {90, 120, 60, 255});
        layer.pixels.fillRect({0, 0, 70, 200}, {0, 0, 0, 0}); // une bande transparente à gauche
        const Mask sel = Mask::rect(300, 200, {140, 90, 20, 20});
        CafRequest rq;
        rq.sampling = CafSampling::Rectangular;
        std::string error;
        auto plan = contentAwarePlan(layer, {}, sel, {0, 0, 300, 200}, rq, &error);
        CHECK(plan && plan->window == samplingWindow({140, 90, 20, 20}, {0, 0, 300, 200}) && plan->rect == plan->window);
        const auto at = [&](const CafPlan& p, int x, int y) { return static_cast<size_t>(y - p.rect.y) * p.rect.w + (x - p.rect.x); };
        CHECK(plan->hole[at(*plan, 150, 100)] && !plan->source[at(*plan, 150, 100)] && plan->source[at(*plan, 100, 100)]);
        CHECK(plan->rect.contains(60, 100) && !plan->source[at(*plan, 60, 100)]); // transparent : pas une source
        // Lasso qui retire tout : zone vide, refusée
        rq.edits.push_back({CafFillEdit::Op::Subtract, {{100, 50}, {200, 50}, {200, 150}, {100, 150}}, 0});
        CHECK(!contentAwarePlan(layer, {}, sel, {0, 0, 300, 200}, rq, &error) && error == "La zone de remplissage est vide.");
        // Lasso qui ajoute, puis Dilater : plus grand ; un pixel ajouté est couvert en plein
        rq.edits = {{CafFillEdit::Op::Add, {{170, 90}, {180, 90}, {180, 100}, {170, 100}}, 0}, {CafFillEdit::Op::Expand, {}, 2}};
        plan = contentAwarePlan(layer, {}, sel, {0, 0, 300, 200}, rq, &error);
        CHECK(plan && plan->hole[at(*plan, 175, 95)] && plan->cover[at(*plan, 175, 95)] == 1 && plan->hole[at(*plan, 138, 100)]);
        // Personnalisée sans trait qui ajoute : rien à échantillonner ; avec un trait, sa zone
        rq = {};
        rq.sampling = CafSampling::Custom;
        CHECK(!contentAwarePlan(layer, {}, sel, {0, 0, 300, 200}, rq, &error) && error == kCafNothingToSample);
        rq.strokes = {{true, 10, {{250, 30}, {280, 30}}}};
        plan = contentAwarePlan(layer, {}, sel, {0, 0, 300, 200}, rq, &error);
        CHECK(plan && plan->source[at(*plan, 260, 30)] && !plan->source[at(*plan, 100, 100)] && plan->rect.contains(285, 30));
        // Le remplissage écrit dans le calque, selon la couverture
        const std::vector<float> filled = contentAwareFilled(*plan);
        Plane target = layer;
        target.pixels.fillRect({140, 90, 20, 20}, {255, 0, 0, 255});
        const Rect changed = writeContentAwareFill(target, *plan, filled);
        const Rgba8 p = target.pixelAt(150, 100);
        CHECK(!changed.empty() && p.r == 90 && p.g == 120 && p.b == 60);
    }
}

static void testTrap()
{
    {
        std::vector<float> px(8 * 4 * 4, 0.f);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 8; ++x) px[static_cast<size_t>((y * 8 + x) * 4 + (x < 4 ? 0 : 1))] = 1;
        trapInks(px.data(), 8, 4, 4, 1);
        CHECK(px[3 * 4 + 1] == 1 && px[4 * 4 + 0] == 1); // x = 3 reçoit du magenta, x = 4 du cyan
        CHECK(px[2 * 4 + 1] == 0 && px[5 * 4 + 0] == 0); // un pixel seulement
    }
    {
        // Largeur 3 par les blocs (fenêtre de 7) : comparé au maximum direct sur une ligne irrégulière
        const int w = 23;
        std::vector<float> px(static_cast<size_t>(w) * 4, 0.f), want;
        for (int x = 0; x < w; ++x) {
            px[static_cast<size_t>(x) * 4] = static_cast<float>((x * 7) % 11) / 10.f;
            px[static_cast<size_t>(x) * 4 + 3] = 0.05f; // encré partout
        }
        want = px;
        for (int x = 0; x < w; ++x)
            for (int k = std::max(0, x - 3); k <= std::min(w - 1, x + 3); ++k)
                want[static_cast<size_t>(x) * 4] = std::max(want[static_cast<size_t>(x) * 4], px[static_cast<size_t>(k) * 4]);
        trapInks(px.data(), w, 1, 4, 3);
        CHECK(px == want);
    }
    {
        // Sur le calque d'un document CMJN : le papier (sans encre) reste vide
        Document d = exactDocument({ColorMode::Cmyk, SampleType::U16}, {{0, 0, 0, 0, 1}});
        std::vector<float> half;
        for (int i = 0; i < 2 * 8; ++i) half.insert(half.end(), {1, 0, 0, 0, 1});
        writeNative(d.layer(0).pixels, d.color, {2, 0, 2, 8}, half.data());
        half.clear();
        for (int i = 0; i < 2 * 8; ++i) half.insert(half.end(), {0, 1, 0, 0, 1});
        writeNative(d.layer(0).pixels, d.color, {4, 0, 2, 8}, half.data());
        CHECK(!trap(d.layer(0), d.bounds(), 1).empty());
        const auto c3 = exactAt(d.layer(0), d.color, 3, 4), m4 = exactAt(d.layer(0), d.color, 4, 4), paper = exactAt(d.layer(0), d.color, 1, 4);
        CHECK(c3[0] == 1 && c3[1] == 1 && m4[0] == 1 && m4[1] == 1 && c3[4] == 1);
        CHECK(paper[0] == 0 && paper[1] == 0);
        Document rgb(8, 8);
        rgb.addLayer("Calque");
        CHECK(trap(rgb.layer(0), rgb.bounds(), 1).empty()); // hors du CMJN : rien
    }
}

// Les flous sur les couches exactes du document : 16 bits sans paliers, 32 bits sans borne, encre noire comprise
static void testExactFilters()
{
    const auto blurred = [](PixelFormat f, std::vector<float> a, std::vector<float> b, const Mask& sel = {}) {
        Document d = exactDocument(f, {a});
        std::vector<float> half;
        for (int i = 0; i < 4 * 8; ++i) half.insert(half.end(), b.begin(), b.end());
        writeNative(d.layer(0).pixels, d.color, {0, 0, 4, 8}, half.data());
        applyFilter(d.layer(0), d.bounds(), sel, false, [](FloatImage& px, int w, int h, int, int) { boxBlur(px, w, h, 1); }, false, FilterReach::Layer,
                    {FilterSamples::Channels, {}});
        return std::pair{exactAt(d.layer(0), d.color, 3, 4), exactAt(d.layer(0), d.color, 7, 4)};
    };
    // À la limite des deux moitiés : deux pixels de l'une, un de l'autre
    const auto [mid, far] = blurred({ColorMode::Rgb, SampleType::U16}, {.5f, .2f, .1f, 1}, {.5011f, .2f, .1f, 1});
    CHECK(near(mid[0], (2 * .5011f + .5f) / 3) && near(far[0], .5f) && mid[3] == 1);
    CHECK(near(blurred({ColorMode::Rgb, SampleType::F32}, {3, 0, 0, 1}, {9, 0, 0, 1}).first[0], 7, 1e-4f));
    const auto ink = blurred({ColorMode::Cmyk, SampleType::U16}, {.1f, .2f, .3f, .4f, 1}, {.4f, .2f, .3f, .7f, 1}).first;
    CHECK(near(ink[0], .3f) && near(ink[1], .2f) && near(ink[3], .6f) && ink[4] == 1);
    CHECK(near(blurred({ColorMode::Grayscale, SampleType::U16}, {.1f, 1}, {.4f, 1}).first[0], .3f));
    // Hors de la sélection, les valeurs ne bougent pas d'un bit
    const auto kept = blurred({ColorMode::Cmyk, SampleType::U8}, {.2f, .4f, .6f, .2f, 1}, {.4f, .4f, .6f, .2f, 1}, Mask::rect(8, 8, {4, 0, 4, 8})).first;
    CHECK(kept[0] == 102 / 255.f && kept[3] == 51 / 255.f);
    // Flou de surface : au-delà de 256 niveaux, par rangs (grand rayon) comme en direct (petit)
    FloatImage fine(40 * 40 * 4, 1), direct;
    for (size_t i = 0; i < 1600; ++i) fine[i * 4] = fine[i * 4 + 1] = fine[i * 4 + 2] = .5f + static_cast<float>(i * 7919 % 997) * 1e-5f;
    FloatImage coarse = fine;
    surfaceBlur(fine, 40, 40, 12, 30, true);
    surfaceBlur(coarse, 40, 40, 12, 30);
    float sum = 0, weights = 0;
    for (int y = 0; y < 25; ++y)
        for (int x = 0; x < 25; ++x) {
            const float v = .5f + static_cast<float>((y * 40 + x) * 7919 % 997) * 1e-5f, v0 = .5f + static_cast<float>((12 * 40 + 12) * 7919 % 997) * 1e-5f;
            const float k = 1 - std::abs(v - v0) / (30.f / 255 * 2.5f);
            sum += v * k, weights += k;
        }
    CHECK(near(fine[(12 * 40 + 12) * 4], sum / weights, 1e-6f) && std::abs(coarse[(12 * 40 + 12) * 4] - sum / weights) > 1e-5f);
    // Flou optimisé : une différence d'encre noire seule suffit à séparer deux pixels ; contours en blanc du papier
    FloatImage cmy(3 * 4, .2f), black(3 * 4, .1f);
    for (size_t i = 0; i < 3; ++i) cmy[i * 4 + 3] = black[i * 4 + 3] = 1;
    for (size_t c = 0; c < 3; ++c) black[8 + c] = .9f;
    cmy[4] = .22f;
    FloatImage c2 = cmy, k2 = black;
    smartBlur(c2, k2, {ColorMode::Cmyk, SampleType::U16}, 3, 1, 1, 40, 2, SmartBlurMode::Normal);
    CHECK(near(k2[0], .1f) && near(k2[8], .9f) && c2[0] > .2f && near(c2[8], .2f));
    smartBlur(cmy, black, {ColorMode::Cmyk, SampleType::U16}, 3, 1, 1, 40, 2, SmartBlurMode::EdgeOnly);
    CHECK(near(black[8], 0) && near(cmy[8], 0) && black[0] + cmy[0] > .9f);
    // Flou de l'objectif : sans borne à 1, et l'éclaircie retire de l'encre
    FloatImage hot(5 * 5 * 4, 4), none;
    for (size_t i = 3; i < hot.size(); i += 4) hot[i] = 1;
    LensSpec lens;
    lens.radius = 2;
    lensBlur(hot, none, {ColorMode::Rgb, SampleType::F32}, 5, 5, 0, 0, lens);
    CHECK(near(hot[12 * 4], 4, 1e-4f));
    FloatImage pale(5 * 5 * 4, .1f), noInk(5 * 5 * 4, .0f);
    for (size_t i = 3; i < pale.size(); i += 4) pale[i] = noInk[i] = 1;
    lens.brightness = 25, lens.threshold = 100;
    lensBlur(pale, noInk, {ColorMode::Cmyk, SampleType::U16}, 5, 5, 0, 0, lens);
    CHECK(pale[12 * 4] < .05f && near(noInk[12 * 4], 0)); // moins d'encre
    // Moyenne en RVB, reposée dans les encres du document
    Document g = exactDocument({ColorMode::Grayscale, SampleType::U16}, {{.25f, 1}});
    const float one[2] = {.75f, 1};
    writeNative(g.layer(0).pixels, g.color, {0, 0, 1, 1}, one);
    applyFilter(g.layer(0), g.bounds(), {}, false, [](FloatImage& px, int w, int h, int, int) { averageColor(px, w, h, nullptr); }, false, FilterReach::Canvas,
                {FilterSamples::Rgb, {}});
    CHECK(near(exactAt(g.layer(0), g.color, 5, 5)[0], .25f + .5f / 64));
}

// Les outils de retouche sur les valeurs exactes : 16 bits sans paliers, 32 bits sans borne, encre noire et Lab compris
static void testExactRetouch()
{
    const PixelFormat rgb16{ColorMode::Rgb, SampleType::U16}, rgb32{ColorMode::Rgb, SampleType::F32}, cmyk{ColorMode::Cmyk, SampleType::U16};
    const PixelFormat lab{ColorMode::Lab, SampleType::U16}, gray{ColorMode::Grayscale, SampleType::U16}, gray8{ColorMode::Grayscale, SampleType::U8};
    const Rect canvas{0, 0, 48, 48};
    const Mask none; // le mélangeur et l'historique artistique gardent une référence à la sélection
    // b à gauche, a à droite
    const auto halves = [&](PixelFormat f, std::vector<float> b, std::vector<float> a) {
        Document d = exactDocument(f, {a}, 48, 48);
        std::vector<float> half;
        for (int i = 0; i < 24 * 48; ++i) half.insert(half.end(), b.begin(), b.end());
        writeNative(d.layer(0).pixels, d.color, {0, 0, 24, 48}, half.data());
        return d;
    };
    BrushSettings brush;
    brush.size = 16, brush.hardness = 1, brush.spacing = 0.25f;
    const auto retouch = [&](Document& d, RetouchSettings r, bool drag = true) {
        RetouchStroke s(d.layer(0), brush, r, canvas);
        s.begin(20, 24, 1);
        if (drag) s.lineTo(30, 24, 1);
    };
    const auto at = [](const Document& d, int x, int y = 24) { return exactAt(d.layer(0), d.color, x, y); };
    const auto level = [](float v) { return std::abs(v * 255 - std::round(v * 255)) < .01f; };

    for (const PixelFormat f : {rgb16, rgb32, cmyk, lab, gray}) {
        const auto n = static_cast<size_t>(f.channels());
        std::vector<float> b{.301f, .402f, .503f, .604f}, a{.702f, .603f, .404f, .205f};
        b.resize(n - 1), a.resize(n - 1);
        b.push_back(1), a.push_back(1);
        for (const RetouchKind kind : {RetouchKind::Blur, RetouchKind::Sharpen, RetouchKind::Smudge, RetouchKind::Dodge, RetouchKind::Burn, RetouchKind::Sponge, RetouchKind::ColorReplace}) {
            Document d = halves(f, b, a);
            const auto left = at(d, 23), right = at(d, 24), far = at(d, 23, 5);
            RetouchSettings r;
            r.kind = kind;
            r.protectDetail = false;
            r.finger = {200, 60, 40, 255};
            r.mode = kind == RetouchKind::ColorReplace ? BlendMode::Color : BlendMode::Normal;
            r.tolerance = .9f;
            retouch(d, r);
            const auto l2 = at(d, 23), r2 = at(d, 24);
            CHECK(at(d, 23, 5) == far && l2[n - 1] == 1); // hors de la forme : au bit près
            if (n == 2 && (kind == RetouchKind::Sponge || kind == RetouchKind::ColorReplace)) continue; // un gris n'a pas de teinte
            CHECK(l2 != left || r2 != right);
            bool fine = false;
            for (size_t i = 0; i + 1 < n; ++i) fine = fine || !level(l2[i]) || !level(r2[i]);
            CHECK(fine);
            if (kind == RetouchKind::Blur)
                for (size_t i = 0; i + 1 < n; ++i) CHECK((l2[i] - left[i]) * (right[i] - left[i]) > 0); // chaque couche, noir compris
            if (kind == RetouchKind::Sharpen)
                for (size_t i = 0; i + 1 < n; ++i) CHECK((l2[i] - left[i]) * (right[i] - left[i]) < 0);
        }
    }
    // Goutte d'eau d'un tampon : noyau 1 2 1, dosé à 50 % ; un écart de moins d'un niveau 8 bits reste
    {
        Document d = halves(rgb16, {.5f, .5f, .5f, 1}, {.502f, .5f, .5f, 1});
        retouch(d, {.kind = RetouchKind::Blur}, false);
        CHECK(near(at(d, 23)[0], .5f + .002f * .25f * .5f) && near(at(d, 24)[0], .502f - .002f * .25f * .5f));
    }
    // 32 bits : une lumière au-delà du blanc y reste
    {
        RetouchSettings r;
        r.kind = RetouchKind::Smudge;
        Document d = halves(rgb32, {6, 0, 0, 1}, {0, 0, 0, 1});
        retouch(d, r);
        CHECK(at(d, 25)[0] > 1.5f);
        r.kind = RetouchKind::Burn, r.range = ToneRange::Highlights;
        Document e = halves(rgb32, {3, 2, 1, 1}, {3, 2, 1, 1});
        retouch(e, r);
        const auto p = at(e, 24);
        CHECK(p[0] < 2.9f && p[0] > 1 && near(p[0] / p[2], 3, 1e-3f));
        // Tons moyens à 50 % : réponse mesurée sur les valeurs linéaires
        Document m = halves(rgb32, {.25f, 2, 0, 1}, {.25f, 2, 0, 1});
        retouch(m, {.kind = RetouchKind::Dodge}, false);
        CHECK(near(at(m, 20)[0], .25f + 1.34f * .5f * .0625f * std::pow(.75f, 1.5f), 1e-4f) && at(m, 20)[1] == 2 && at(m, 20)[2] == 0);
    }
    // Gris 8 bits : la réponse mesurée sur une seule couche ; Éponge en Lab : la clarté ne bouge pas
    {
        Document g = halves(gray8, {.4f, 1}, {.4f, 1});
        retouch(g, {.kind = RetouchKind::Dodge}, false);
        CHECK(near(at(g, 20)[0], singleChannelMidtones(.4f, false), .5f / 255 + 1e-4f));
        Document l = halves(lab, {.6f, .8f, .3f, 1}, {.6f, .8f, .3f, 1});
        brush.flow = .5f;
        retouch(l, {.kind = RetouchKind::Sponge});
        brush.flow = 1;
        CHECK(near(at(l, 24)[0], .6f) && at(l, 24)[1] < .79f && at(l, 24)[1] > .51f && at(l, 24)[2] > .31f);
    }
    // Gomme d'arrière-plan sur les encres : le côté cliqué s'en va, l'autre, qui n'en diffère que par le noir, reste
    {
        Document d = halves(cmyk, {.2f, .3f, .1f, .05f, 1}, {.2f, .3f, .1f, .85f, 1});
        retouch(d, {.kind = RetouchKind::BackgroundErase, .tolerance = .5f}, false);
        CHECK(at(d, 20)[4] == 0 && at(d, 26)[4] == 1 && near(at(d, 26)[3], .85f));
    }
    // Échantillonner tous les calques : le résultat se pose sur un calque vide, en valeurs exactes
    {
        Document d = halves(cmyk, {.2f, .3f, .1f, .05f, 1}, {.2f, .3f, .1f, .85f, 1});
        d.addLayer("vide");
        Plane seen;
        seen.pixels = d.nativePixels(canvas, false);
        RetouchStroke s(d.layer(1), brush, {.kind = RetouchKind::Blur}, canvas);
        s.setVisible(seen);
        s.begin(24, 24, 1);
        const auto p = exactAt(d.layer(1), d.color, 23, 24);
        CHECK(p[4] == 1 && near(p[3], .05f + .8f * .125f, 1e-4f) && near(p[0], .2f, 1e-4f));
        CHECK(exactAt(d.layer(1), d.color, 2, 2)[4] == 0);
    }

    // Tampon de duplication : les couches mêmes de la source, entre documents du même format ou non
    {
        Document d = halves(cmyk, {.123f, .234f, .345f, .456f, 1}, {.9f, .1f, .2f, .05f, 1});
        const PixelSource from = PixelSource::of(d.layer(0));
        const auto stamp = [&](Document& to, const PixelSource& read) {
            BrushStroke s(to.layer(0), brush, {}, false, canvas);
            s.setSource(read);
            s.begin(36, 24, 1);
        };
        Document same = halves(cmyk, {0, 0, 0, 0, 1}, {0, 0, 0, 0, 1});
        stamp(same, PixelSource([&](int x, int y) { return from(x - 24, y); }, [&](const DocumentColor& c, int x, int y, float* px) { from.read(c, x - 24, y, px); }));
        for (int i = 0; i < 4; ++i) CHECK(near(at(same, 36)[i], at(d, 12)[i]));
        Document other = halves(rgb32, {0, 0, 0, 1}, {0, 0, 0, 1});
        Document light = halves(rgb16, {.5004f, .25f, .75f, 1}, {.5004f, .25f, .75f, 1});
        stamp(other, PixelSource::of(light.layer(0)));
        CHECK(near(at(other, 36)[0], srgbToLinear(.5004f), 1e-4f) && near(at(other, 36)[2], srgbToLinear(.75f), 1e-4f));
        // Motif impressionniste : toujours une couleur par tampon, posée en 16 bits à l'opacité du trait
        BrushSettings half = brush;
        half.opacity = .5f;
        BrushStroke s(light.layer(0), half, {}, false, canvas);
        s.setDabColor([](float, float) { return Rgba8{255, 0, 0, 255}; });
        s.begin(12, 24, 1);
        CHECK(near(at(light, 12)[0], (1 + .5004f) / 2, 1e-4f) && near(at(light, 12)[1], .125f, 1e-4f) && near(at(light, 40)[0], .5004f));
    }
    // Pinceau mélangeur : la brosse ramasse les encres, noir compris
    {
        Document d = halves(cmyk, {.1f, .2f, .3f, .7f, 1}, {.6f, .5f, .1f, .05f, 1});
        MixerState st;
        const MixerSettings m{.wet = 1, .load = 1, .mix = 1, .flow = 1};
        MixerStroke s(d.layer(0), nullptr, 10, 1, .25f, m, st, canvas, none, false);
        s.begin(10, 24);
        s.lineTo(32, 24);
        const auto p = at(d, 28);
        CHECK(p[3] > .1f && p[3] < .7f && p[0] < .59f && !level(p[3]) && at(d, 28, 4)[3] == at(d, 40, 4)[3]);
        Document h = halves(rgb32, {4, 1, 0, 1}, {0, 0, 0, 1});
        MixerState hs;
        MixerStroke t(h.layer(0), nullptr, 10, 1, .25f, m, hs, canvas, none, false);
        t.begin(10, 24);
        t.lineTo(32, 24);
        CHECK(at(h, 26)[0] > 1);
    }
    // Historique artistique : la source revient avec ses encres
    {
        Document src = halves(cmyk, {.123f, .234f, .345f, .456f, 1}, {.123f, .234f, .345f, .456f, 1});
        Document d = halves(cmyk, {0, 0, 0, 0, 1}, {0, 0, 0, 0, 1});
        ArtHistorySettings s;
        s.size = 8, s.hardness = 1, s.style = ArtStyle::TightShort;
        ArtHistoryStroke stroke(d.layer(0), src.layer(0), s, canvas, none, false);
        stroke.begin(10, 24);
        stroke.add(38, 24);
        stroke.finish();
        for (int i = 0; i < 4; ++i) CHECK(near(at(d, 24)[i], at(src, 24)[i], 1e-4f));
    }

    // Corrections : une tache dans une rampe fine disparaît, la rampe reste plus fine que 1/255
    for (const PixelFormat f : {rgb16, rgb32, cmyk, lab, gray}) {
        const auto n = static_cast<size_t>(f.channels());
        const float gain = f.sample == SampleType::F32 ? 4.f : 1.f; // au-delà du blanc en 32 bits
        Document d(96, 96);
        d.color.format = f;
        d.addLayer("rampe");
        std::vector<float> clean, px;
        for (int y = 0; y < 96; ++y)
            for (int x = 0; x < 96; ++x)
                for (size_t c = 0; c < n; ++c) clean.push_back(c + 1 == n ? 1.f : gain * (.4f + static_cast<float>(c) * .03f + static_cast<float>(x) * .0007f));
        px = clean;
        for (int y = 44; y < 52; ++y)
            for (int x = 44; x < 52; ++x)
                for (size_t c = 0; c + 1 < n; ++c) px[(static_cast<size_t>(y) * 96 + static_cast<size_t>(x)) * n + c] = .1f;
        const Rect all = d.bounds();
        const auto fresh = [&] { writeNative(d.layer(0).pixels, d.color, all, px.data()); };
        const auto clear = [&](float tol) {
            bool ok = true, fine = false;
            for (int y = 45; y < 51; ++y)
                for (int x = 45; x < 51; ++x) {
                    const auto p = at(d, x, y);
                    for (size_t c = 0; c + 1 < n; ++c) {
                        ok = ok && near(p[c], clean[(static_cast<size_t>(y) * 96 + static_cast<size_t>(x)) * n + c], tol * gain);
                        fine = fine || !level(p[c]);
                    }
                    ok = ok && p[n - 1] == 1;
                }
            return ok && fine && near(at(d, 5, 5)[0], clean[(5 * 96 + 5) * n]);
        };
        fresh();
        const Plane before = d.layer(0);
        Plane coverage;
        coverage.pixels.fillRect({41, 41, 14, 14}, {255, 255, 255, 255});
        const PixelSource own = PixelSource::of(before);
        const PixelSource shifted([&](int x, int y) { return own(x + 20, y); }, [&](const DocumentColor& c, int x, int y, float* o) { own.read(c, x + 20, y, o); });
        CHECK(!healStroke(d.layer(0), before, coverage, shifted, BlendMode::Normal, false, false, all).empty());
        CHECK(clear(.0005f));
        for (const SpotType type : {SpotType::ContentAware, SpotType::CreateTexture, SpotType::ProximityMatch}) {
            fresh();
            CHECK(!spotHeal(d.layer(0), before, coverage, own, type, 14, BlendMode::Normal, false, false, all).empty());
            CHECK(clear(.02f));
        }
        const Mask sel = Mask::rect(96, 96, {41, 41, 14, 14});
        fresh();
        CHECK(!patchSelection(d.layer(0), sel, all, 22, 0, false, false).empty());
        CHECK(clear(.0005f));
        fresh();
        CHECK(!patchFromContent(d.layer(0), sel, all, 0, false).empty());
        CHECK(clear(.02f));
        fresh();
        CHECK(!contentAwareFill(d.layer(0), sel, all, BlendMode::Normal, 1, false).empty());
        CHECK(clear(.02f));
        fresh();
        CHECK(!removeStrokes(d.layer(0), {{coverage, false}}, own, {}, false, all).empty());
        CHECK(clear(.02f));
        // Déplacement : la tache arrive telle quelle, son ancienne place est remplie
        fresh();
        CHECK(!contentAwareMove(d.layer(0), sel, all, {.dx = 25, .dy = 0}, false).empty());
        CHECK(clear(.03f) && near(at(d, 73, 48)[0], .1f, .01f * gain));
        // Transparence verrouillée sur un calque vide : rien
        Document empty(96, 96);
        empty.color.format = f;
        empty.addLayer("vide");
        empty.layer(0).pixels.setColor(d.layer(0).pixels.color());
        CHECK(healStroke(empty.layer(0), static_cast<const Plane&>(empty.layer(0)), coverage, own, BlendMode::Normal, false, true, all).empty());
    }
    // Yeux rouges : le rouge s'en va en 16 bits et en Lab, l'entourage reste au bit près
    for (const PixelFormat f : {rgb16, lab}) {
        Document d(40, 40);
        d.color.format = f;
        d.addLayer("œil");
        std::vector<float> px;
        for (int y = 0; y < 40; ++y)
            for (int x = 0; x < 40; ++x) {
                const bool pupil = std::hypot(x - 20, y - 20) < 6;
                const PaintColor v = PaintColor::of(d.color, pupil ? std::array<float, 4>{.8f, .1f, .1f, 1} : std::array<float, 4>{.701f, .602f, .503f, 1});
                px.insert(px.end(), v.native.begin(), v.native.begin() + 4);
            }
        writeNative(d.layer(0).pixels, d.color, d.bounds(), px.data());
        const auto skin = at(d, 2, 2);
        CHECK(!redEye(d.layer(0), d.bounds(), 20, 20, 50, 50).empty());
        const auto eye = at(d, 20, 20);
        const std::array<float, 4> c = pixelToRgba(f, eye.data());
        CHECK(c[0] < .3f && std::abs(c[0] - c[1]) < .1f && at(d, 2, 2) == skin);
    }
}

// Copier et Coller, Cache et Échelle basée sur le contenu sur les valeurs exactes
static void testExactClipMatteSeams()
{
    const PixelFormat rgb16{ColorMode::Rgb, SampleType::U16}, rgb32{ColorMode::Rgb, SampleType::F32}, cmyk{ColorMode::Cmyk, SampleType::U16};
    const PixelFormat lab{ColorMode::Lab, SampleType::U16}, gray{ColorMode::Grayscale, SampleType::U16};
    for (const PixelFormat f : {rgb16, rgb32, cmyk, lab, gray}) {
        const auto n = static_cast<size_t>(f.channels());
        std::vector<float> ink{.1234f, .2345f, .3456f, .4567f};
        ink.resize(n - 1);
        ink.push_back(1);
        Document d = exactDocument(f, {ink}, 24, 24);
        // Copie d'un rectangle à demi sélectionné, collée dans un autre document du même format : les mêmes valeurs
        std::vector<uint8_t> half(24 * 24, 128);
        const Mask sel = Mask::fromBytes(24, 24, half.data(), 24);
        const PixelClip clip = copyPixels(d.layer(0), {4, 5, 10, 8}, sel);
        CHECK(clip.size == (Rect{0, 0, 10, 8}) && clip.plane.x == 4 && clip.plane.y == 5);
        Document to(24, 24);
        to.color.format = f;
        to.addLayer("collé");
        pastePixels(to.layer(0), to.color, clip);
        const auto p = exactAt(to.layer(0), to.color, 9, 7);
        for (size_t c = 0; c + 1 < n; ++c) CHECK(near(p[c], ink[c]));
        CHECK(near(p[n - 1], 128 / 255.f) && exactAt(to.layer(0), to.color, 10, 7)[n - 1] == 0);
        // Vers un autre format : par le RVB, sans passer par 8 bits
        Document deep(24, 24);
        deep.color.format = rgb16;
        deep.addLayer("collé");
        pastePixels(deep.layer(0), deep.color, clip);
        std::array<float, 4> want = pixelToRgba(f, ink.data());
        if (f == rgb32)
            for (size_t c = 0; c < 3; ++c) want[c] = linearToSrgb(want[c]);
        for (size_t c = 0; c < 3; ++c) CHECK(near(exactAt(deep.layer(0), deep.color, 9, 7)[c], want[c], 1e-4f));

        // Échelle : un aplat reste un aplat, à la valeur près ; une rampe garde son sens et sa finesse
        for (const float amount : {1.f, .5f}) {
            const std::vector<float> flat = contentAwareScaledExact(d.layer(0), d.color, d.bounds(), 17, 30, {.amount = amount, .skinTones = true});
            CHECK(flat.size() == 17 * 30 * n);
            for (size_t i = 0; i < flat.size(); ++i) CHECK(near(flat[i], ink[i % n], 1e-4f));
        }
    }
    // 32 bits : une lumière de 5 traverse la mise à l'échelle
    Document hdr = exactDocument(rgb32, {{5, 2, .5f, 1}}, 12, 12);
    const std::vector<float> wide = contentAwareScaledExact(hdr.layer(0), hdr.color, hdr.bounds(), 18, 12, {});
    CHECK(near(wide[0], 5, 1e-3f) && near(wide[17 * 4], 5, 1e-3f));

    // Retirer le cache : la couleur vraie, plus fine que 1/255
    Document m = exactDocument(rgb16, {{.3003f, .1501f, 0, .6f}}, 4, 4);
    removeMatte(m.layer(0), Matte::Black, {});
    CHECK(near(exactAt(m.layer(0), m.color, 1, 1)[0], .3003f / .6f, 5e-5f) && near(exactAt(m.layer(0), m.color, 1, 1)[3], .6f));
    // Supprimer la frange d'un carré d'encres : le bord prend la couleur de l'intérieur
    Document e(16, 16);
    e.color.format = cmyk;
    e.addLayer("carré");
    const auto square = [&](Rect r, std::vector<float> v) {
        std::vector<float> px;
        for (int i = 0; i < r.w * r.h; ++i) px.insert(px.end(), v.begin(), v.end());
        writeNative(e.layer(0).pixels, e.color, r, px.data());
    };
    square({2, 2, 12, 12}, {0, 0, 0, 0, 1});
    square({3, 3, 10, 10}, {.2f, .4f, .1f, 0, 1});
    const auto inside = exactAt(e.layer(0), e.color, 8, 8);
    const std::array<float, 4> core = pixelToRgba(cmyk, inside.data());
    defringe(e.layer(0), 1, {});
    const std::array<float, 4> edge = pixelToRgba(cmyk, exactAt(e.layer(0), e.color, 2, 8).data());
    for (size_t c = 0; c < 3; ++c) CHECK(near(edge[c], core[c], 2e-3f));
    CHECK(exactAt(e.layer(0), e.color, 8, 8) == inside); // l'intérieur au bit près
}

// Motifs pris dans un document 16 ou 32 bits, CMJN, Lab ou gris : Remplir et le Tampon de motif gardent ses valeurs
static void testExactPatterns()
{
    const PixelFormat rgb16{ColorMode::Rgb, SampleType::U16}, rgb32{ColorMode::Rgb, SampleType::F32}, cmyk{ColorMode::Cmyk, SampleType::U16};
    const PixelFormat lab{ColorMode::Lab, SampleType::U16}, gray{ColorMode::Grayscale, SampleType::U16};
    for (const PixelFormat f : {rgb16, rgb32, cmyk, lab, gray}) {
        const auto n = static_cast<size_t>(f.channels());
        std::vector<float> a{.1234f, .2345f, .3456f, .4567f}, b{.6543f, .5432f, .4321f, .0123f};
        a.resize(n - 1), b.resize(n - 1);
        a.push_back(1), b.push_back(1);
        // Motif de 4 × 4 : deux colonnes de a, deux de b, pris ailleurs qu'à l'origine
        Document d = exactDocument(f, {b}, 12, 12);
        std::vector<float> left;
        for (int i = 0; i < 2 * 12; ++i) left.insert(left.end(), a.begin(), a.end());
        writeNative(d.layer(0).pixels, d.color, {4, 0, 2, 12}, left.data());
        Pattern p{"motif", 4, 4, std::vector<uint8_t>(4 * 4 * 4, 255)}; // l'image 8 bits, fausse exprès, ne sert pas
        p.exact = std::make_shared<const PixelClip>(copyPixels(d.layer(0), {4, 4, 4, 4}, {}));
        const auto is = [&](const Document& doc, int x, int y, const std::vector<float>& want, float tol = 2e-5f) {
            const auto v = exactAt(doc.layer(0), doc.color, x, y);
            bool ok = true;
            for (size_t c = 0; c < n; ++c) ok = ok && near(v[c], want[c], tol);
            return ok;
        };
        Document filled = exactDocument(f, {std::vector<float>(n, 0)}, 16, 16);
        fillPattern(filled.layer(0), filled.bounds(), p, {}, {});
        CHECK(is(filled, 0, 0, a) && is(filled, 5, 9, a) && is(filled, 2, 3, b) && is(filled, 15, 15, b));
        // Tampon : à l'échelle 1, puis doublé, puis réduit à la moyenne des deux couleurs
        const auto stamped = [&](const PatternPlacement& place) {
            Document to = exactDocument(f, {b}, 32, 32);
            BrushSettings brush;
            brush.size = 20, brush.hardness = 1;
            BrushStroke s(to.layer(0), brush, {}, false, to.bounds());
            s.setSource(patternSource(p, place, to.layer(0).pixels.color()));
            s.begin(16, 16, 1);
            return to;
        };
        const Document one = stamped({});
        CHECK(is(one, 16, 16, a) && is(one, 18, 16, b) && is(one, 13, 14, a));
        const Document twice = stamped({.scale = 2});
        CHECK(is(twice, 17, 16, a) && is(twice, 18, 16, a) && is(twice, 21, 16, b));
        std::vector<float> mean(n);
        for (size_t c = 0; c < n; ++c) mean[c] = (a[c] + b[c]) / 2;
        for (const double scale : {.25, .02}) CHECK(is(stamped({.scale = scale}), 16, 16, mean, 2e-2f));
        // Impressionniste : la couleur d'un pixel du motif
        const PatternSampler sampler(p, {}, &d.color);
        float px[5];
        sampler.dabRead(5, 5, px);
        const std::vector<float> dab(px, px + n);
        for (size_t c = 0; c < n; ++c) CHECK(near(dab[c], a[c]) || near(dab[c], b[c]));
    }
    // Sans valeurs exactes, un motif réduit garde quand même des moyennes plus fines que 1/255 en 16 bits
    Pattern plain{"gris", 2, 1, {100, 100, 100, 255, 101, 101, 101, 255}};
    Document d = exactDocument(rgb16, {{0, 0, 0, 1}}, 8, 8);
    const PixelSource s = patternSource(plain, {.scale = .5}, d.layer(0).pixels.color());
    float px[5];
    s.read(d.color, 3, 3, px);
    CHECK(near(px[0], 100.5f / 255, 1e-4f) && px[3] == 1);
}

// Le même motif dans un calque de remplissage et une incrustation : ses valeurs arrivent au document, et reviennent des
// fichiers .imagine et PSD
// Objets dynamiques : le contenu garde le format du document, et ses pixels y reviennent sans passer par 8 bits
static void testExactSmartObjects()
{
    const PixelFormat rgb16{ColorMode::Rgb, SampleType::U16}, rgb32{ColorMode::Rgb, SampleType::F32}, cmyk{ColorMode::Cmyk, SampleType::U16};
    const PixelFormat lab{ColorMode::Lab, SampleType::U16}, gray{ColorMode::Grayscale, SampleType::U16}, ink8{ColorMode::Cmyk, SampleType::U8};
    for (const PixelFormat f : {rgb16, rgb32, cmyk, lab, gray, ink8}) {
        std::vector<float> v{.1234f, .2345f, .3456f, .4567f};
        v.resize(static_cast<size_t>(f.colors()));
        v.push_back(1);
        Document d = exactDocument(f, {v}, 12, 10);
        const DocumentColor color = d.color;
        const std::array<float, 5> want = exactAt(d.layer(0), color, 5, 5);
        const auto is = [&](const Document& o, int x, int y) {
            const std::array<float, 5> px = exactAt(o.layer(0), o.color, x, y);
            bool ok = true;
            for (size_t c = 0; c < v.size(); ++c) ok = ok && near(px[c], want[c]);
            return ok;
        };
        CHECK(convertToSmartObject(d));
        CHECK(d.layer(0).smart && d.layer(0).smart->contents->color == color);
        CHECK(is(d, 5, 5));
        // Recalculé, puis en calques
        renderSmartObject(d.layer(0));
        CHECK(is(d, 5, 5) && is(d, 11, 9));
        Document back = d;
        CHECK(convertSmartToLayers(back, 0) >= 0);
        CHECK(is(back, 5, 5));
        // Placé dans un document RVB 8 bits, puis RVB 16 bits : converti, au format de celui-ci
        const std::shared_ptr<const Document> inner = d.layer(0).smart->contents;
        Document plain(12, 10);
        plain.addLayer("o");
        plain.layer(0) = smartLayerFromDocument(*inner, "o", "o.imagine", {}, {}, 0, &plain.color);
        CHECK(!plain.layer(0).pixels.color() && plain.layer(0).pixelAt(5, 5).a == 255);
        Document deep(12, 10);
        deep.color.format = rgb16;
        deep.addLayer("o");
        deep.layer(0) = smartLayerFromDocument(*inner, "o", "o.imagine", {}, {}, 0, &deep.color);
        CHECK(deep.layer(0).pixels.color() && *deep.layer(0).pixels.color() == deep.color);
        const std::array<float, 5> shown = exactAt(deep.layer(0), deep.color, 5, 5);
        const Rgba8 p = plain.layer(0).pixelAt(5, 5);
        CHECK(near(shown[0], p.r / 255.f, .006f) && near(shown[1], p.g / 255.f, .006f) && near(shown[2], p.b / 255.f, .006f));
        CHECK(convertSmartToLayers(deep, 0) >= 0); // le calque du contenu prend le format du document
        const std::array<float, 5> out = exactAt(deep.layer(0), deep.color, 5, 5);
        CHECK(near(out[0], shown[0], 1e-3f) && near(out[1], shown[1], 1e-3f) && near(out[2], shown[2], 1e-3f));
    }
}

// Modes d'empilement hors du RVB 8 bits
static void testExactStacks()
{
    for (const SampleType s : {SampleType::U16, SampleType::F32}) {
        Document d = exactDocument({ColorMode::Rgb, s}, {{.1f, .2f, .3f, 1}, {.1003f, .4f, .9f, 1}}, 6, 6);
        d.setLayerSelected(0, true), d.setLayerSelected(1, true);
        CHECK(convertToSmartObject(d) && d.layerCount() == 1);
        SmartObject sm = *d.layer(0).smart;
        sm.stackMode = StackStat::Mean;
        d.layer(0).smart = std::make_shared<const SmartObject>(sm);
        renderSmartObject(d.layer(0));
        const std::array<float, 5> px = exactAt(d.layer(0), d.color, 3, 3);
        CHECK(near(px[0], .10015f) && near(px[1], .3f) && near(px[2], .6f) && px[3] == 1);
    }
    // Les statistiques d'un document 32 bits (population, sans codage)
    const auto v = [](std::vector<float> x, StackStat s) { return stackValue(x, s, true); };
    CHECK(near(v({0, 2}, StackStat::Variance), 1) && near(v({0, 4}, StackStat::StandardDeviation), 2));
    CHECK(near(v({1, 2, 3}, StackStat::Skewness), .5f) && near(v({1, 1}, StackStat::Skewness), .5f));
    CHECK(near(v({0, 2}, StackStat::Kurtosis), .1f) && v({1, 1}, StackStat::Kurtosis) == 0);
    CHECK(near(v({2, 5}, StackStat::Summation), 7));
}

static void testExactPatternLayers()
{
    const PixelFormat rgb16{ColorMode::Rgb, SampleType::U16}, rgb32{ColorMode::Rgb, SampleType::F32}, cmyk{ColorMode::Cmyk, SampleType::U16};
    const PixelFormat lab{ColorMode::Lab, SampleType::U16}, gray{ColorMode::Grayscale, SampleType::U16}, ink8{ColorMode::Cmyk, SampleType::U8};
    const auto motif = [](PixelFormat f, float alpha = 1) {
        const auto n = static_cast<size_t>(f.channels());
        std::vector<float> v{.1234f, .2345f, .3456f, .4567f};
        v.resize(n - 1);
        v.push_back(alpha);
        const Document d = exactDocument(f, {v}, 6, 5);
        Pattern p{"motif", 6, 5, std::vector<uint8_t>(6 * 5 * 4, 255)}; // l'image 8 bits, fausse exprès, ne sert pas
        p.exact = std::make_shared<const PixelClip>(copyPixels(d.layer(0), d.bounds(), {}));
        return p;
    };
    const auto fillOf = [](const Pattern& p) {
        FillContent f{.kind = FillContent::Kind::Pattern};
        f.patternName = p.name, f.patternWidth = p.width, f.patternHeight = p.height, f.patternPixels = p.rgba, f.patternExact = p.exact;
        return f;
    };
    const auto composite = [](const Document& d, int x, int y) {
        std::array<float, 4> px{};
        d.compositeNative({x, y, 1, 1}, px.data());
        return px;
    };
    for (const PixelFormat f : {rgb16, rgb32, cmyk, lab, gray, ink8}) {
        const Pattern p = motif(f);
        const DocumentColor& own = *p.exact->plane.pixels.color();
        float px[5];
        PixelSource::of(p.exact->plane).read(own, 2, 2, px);
        const std::array<float, 4> want = pixelToRgba(f, px, nullptr);
        const auto is = [&](const std::array<float, 4>& v) {
            bool ok = true;
            for (size_t c = 0; c < 4; ++c) ok = ok && near(v[c], want[c], 2e-4f);
            return ok;
        };
        Document d = exactDocument(f, {std::vector<float>(static_cast<size_t>(f.channels()), 0)}, 16, 16);
        d.layer(0).fill = std::make_shared<const FillContent>(fillOf(p));
        CHECK(is(composite(d, 9, 9)));
        // L'incrustation, sur un calque d'une autre couleur
        Document s = exactDocument(f, {std::vector<float>(static_cast<size_t>(f.channels()), 1)}, 16, 16);
        Effect e = defaultEffect(FxKind::PatternOverlay);
        e.pattern = p;
        LayerStyle styled{true, {defaultEffect(FxKind::ColorOverlay), e}};
        styled.items[0].enabled = false;
        s.layer(0).style = std::make_shared<const LayerStyle>(styled);
        CHECK(is(composite(s, 9, 9)));
        e.patternScale = .05f; // lu dans sa copie floutée
        styled.items[1] = e;
        s.layer(0).style = std::make_shared<const LayerStyle>(styled);
        CHECK(is(composite(s, 9, 9)));
        // .imagine
        const std::vector<uint8_t> fill = encodeFill(*d.layer(0).fill);
        const auto back = decodeFill(fill.data(), fill.size());
        CHECK(back && sameClip(back->patternExact, p.exact) && encodeFill(*back) == fill);
        const std::vector<uint8_t> style = encodeStyle(*s.layer(0).style);
        const auto worn = decodeStyle(style.data(), style.size());
        CHECK(worn && worn->items.size() == 2 && !worn->items[0].pattern.exact && sameClip(worn->items[1].pattern.exact, p.exact));
        CHECK(worn && worn->items[1].patternScale == .05f);
        for (size_t cut = 0; cut < fill.size(); cut += 7) decodeFill(fill.data(), cut); // un fichier coupé ne fait rien tomber
        for (size_t cut = 0; cut < style.size(); cut += 97) decodeStyle(style.data(), cut);
        // PSD
        std::string error;
        std::vector<std::string> warnings;
        for (Document* out : {&d, &s}) {
            const auto bytes = writePsd(*out, error, &warnings);
            Document in(1, 1);
            CHECK(!bytes.empty() && readPsd(bytes, in, error, &warnings));
            if (in.layerCount() != 1) {
                CHECK(false);
                continue;
            }
            const Layer& l = in.layer(0);
            const auto& read = out == &d ? (l.fill ? l.fill->patternExact : nullptr) : (l.style && !l.style->items.empty() ? l.style->items.back().pattern.exact : nullptr);
            CHECK(sameClip(read, p.exact));
        }
    }
    // Une copie transparente garde son alpha
    Document clear = exactDocument(rgb16, {{0, 0, 0, 0}}, 8, 8);
    clear.layer(0).fill = std::make_shared<const FillContent>(fillOf(motif(rgb16, .25f)));
    CHECK(near(composite(clear, 3, 3)[3], .25f, 1e-4f) && near(composite(clear, 3, 3)[0], .1234f, 2e-4f));
    // Un motif 32 bits, en lumière linéaire, se pose en sRVB dans un document 16 bits ; l'inverse aussi
    Document mixed = exactDocument(rgb16, {{0, 0, 0, 0}}, 8, 8);
    mixed.layer(0).fill = std::make_shared<const FillContent>(fillOf(motif(rgb32)));
    CHECK(near(composite(mixed, 3, 3)[1], linearToSrgb(.2345f), 2e-4f));
    Document light = exactDocument(rgb32, {{0, 0, 0, 0}}, 8, 8);
    light.layer(0).fill = std::make_shared<const FillContent>(fillOf(motif(rgb16)));
    CHECK(near(composite(light, 3, 3)[1], srgbToLinear(.2345f), 2e-4f));
    // Un motif en couleur dans un document en gris : le gris du profil (bleu 69, vert 221, rouge 129, mesurés par PhotoCraft),
    // en calque de remplissage comme avec Remplir
    const std::array<std::pair<std::array<uint8_t, 3>, int>, 3> measured{{{{0, 0, 255}, 69}, {{0, 255, 0}, 221}, {{255, 0, 0}, 129}}};
    for (const auto& [c, level] : measured) {
        const Pattern p{"couleur", 1, 1, {c[0], c[1], c[2], 255}};
        Document g = exactDocument({ColorMode::Grayscale, SampleType::U8}, {{0, 0}, {0, 0}}, 8, 8);
        g.layer(0).fill = std::make_shared<const FillContent>(fillOf(p));
        CHECK(near(composite(g, 3, 3)[0] * 255, static_cast<float>(level), 2)); // tolérance de PhotoCraft
        fillPattern(g.layer(1), g.bounds(), p, {}, {});
        CHECK(near(exactAt(g.layer(1), g.color, 3, 3)[0] * 255, static_cast<float>(level), 2));
    }
}

// Les autres filtres sur les couches exactes (règles de PhotoCraft, crates/algo) : encres lues en clarté, luminance commune
static void testExactFilterModes()
{
    const PixelFormat rgb16{ColorMode::Rgb, SampleType::U16}, rgb32{ColorMode::Rgb, SampleType::F32}, cmyk{ColorMode::Cmyk, SampleType::U16}, lab{ColorMode::Lab, SampleType::U16};
    const auto run = [](PixelFormat f, std::vector<float> a, std::vector<float> b, const FilterExact& exact, const std::function<void(FloatImage&, int, int, int, int)>& fn = {}) {
        Document d = exactDocument(f, {a}, 24, 24);
        std::vector<float> half;
        for (int i = 0; i < 12 * 24; ++i) half.insert(half.end(), b.begin(), b.end());
        writeNative(d.layer(0).pixels, d.color, {0, 0, 12, 24}, half.data()); // b à gauche, a à droite
        applyFilter(d.layer(0), d.bounds(), {}, false, fn, false, FilterReach::Layer, exact);
        std::vector<std::array<float, 5>> px;
        for (int x = 0; x < 24; ++x) px.push_back(exactAt(d.layer(0), d.color, x, 12));
        return px;
    };
    const FilterExact channels{FilterSamples::Channels, {}, {}}, rgb{FilterSamples::Rgb, {}, {}};
    const std::vector<float> dark{.2f, .3f, .4f, .5f, 1}, pale{.1f, .3f, .2f, .05f, 1}; // encres

    // Passe-haut : un écart plus fin que 1/255 en 16 bits ; sans borne en 32 bits
    const auto high = [](FloatImage& px, int w, int h, int, int) { highPass(px, w, h, 3); };
    const auto hp = run(rgb16, {.5f, .5f, .5f, 1}, {.501f, .5f, .5f, 1}, channels, high);
    CHECK(hp[11][0] > .5002f && hp[11][0] < .5005f && hp[12][0] < .4998f && near(hp[11][1], .5f));
    CHECK(run(rgb32, {0, 0, 0, 1}, {8, 0, 0, 1}, channels, high)[11][0] > 3);
    // Accentuation des encres, noir compris
    const auto sharp = run(cmyk, dark, pale, channels, [](FloatImage& px, int w, int h, int, int) { unsharpMask(px, w, h, 100, 1, 0, true); });
    CHECK(sharp[12][3] > .55f && sharp[12][0] > .205f && near(sharp[12][1], .3f) && near(sharp[20][3], .5f));
    // Maximum : le blanc du papier gagne, donc le moins d'encre ; les quatre encres suivent
    const auto most = run(cmyk, dark, pale, perChannel([](FloatImage& px, int w, int h, int, int, int) { minMax(px, w, h, 2, true, false); }, true));
    CHECK(near(most[13][3], .05f) && near(most[13][0], .1f) && near(most[14][3], .5f) && most[13][4] == 1);
    // Solarisation : les encres sous 50 % s'inversent ; Tracé des contours : papier blanc, trait d'encre
    const auto sol = run(cmyk, dark, pale, perChannel([](FloatImage& px, int w, int h, int, int, int) { solarize(px, w, h); }, true));
    CHECK(near(sol[20][0], .8f) && near(sol[20][3], .5f) && near(sol[2][3], .95f));
    const auto edges = run(cmyk, dark, pale, perChannel([](FloatImage& px, int w, int h, int, int, int) { findEdges(px, w, h); }, true));
    CHECK(near(edges[20][0], 0) && near(edges[20][3], 0) && near(edges[12][3], 1) && near(edges[12][1], 0) && near(edges[12][0], .4f, 1e-4f));
    // Personnalisé : un décalage positif éclaircit, donc retire de l'encre
    std::array<float, 25> one{};
    one[12] = 1;
    const auto shifted = run(cmyk, dark, pale, perChannel([one](FloatImage& px, int w, int h, int, int, int) { customKernel(px, w, h, one, 1, 25.5f); }, true));
    CHECK(near(shifted[20][0], .1f) && near(shifted[20][3], .4f));
    // Bruit : chaque encre a le sien ; monochromatique, le même pour toutes
    const auto noise = [&](bool mono) {
        return run(cmyk, dark, dark, perChannel([mono](FloatImage& px, int w, int h, int x0, int y0, int first) { addNoise(px, w, h, x0, y0, 10, false, mono, 5, first); }, false))[7];
    };
    const auto own = noise(false), same = noise(true);
    CHECK(!near(own[0] - .2f, own[3] - .5f, 1e-3f) && near(same[0] - .2f, same[3] - .5f) && !near(same[0], .2f, 1e-4f));
    // Mezzo-tinto : encres pures ; en Lab, par le RVB (les couches a et b ne sont pas des intensités)
    const FilterExact mezzo = perChannel([](FloatImage& px, int w, int h, int x0, int y0, int first) { mezzotint(px, w, h, x0, y0, MezzotintType::FineDots, 3, first); }, false, ColorMode::Lab);
    for (const auto& p : run(cmyk, dark, pale, mezzo)) CHECK((p[0] == 0 || p[0] == 1) && (p[3] == 0 || p[3] == 1));
    for (const auto& p : run(lab, {.5f, .5f, .5f, 1}, {.9f, .5f, .5f, 1}, mezzo)) {
        const std::array<float, 4> c = pixelToRgba(lab, p.data());
        for (int k = 0; k < 3; ++k) CHECK(near(c[k], 0, .02f) || near(c[k], 1, .02f));
    }
    // Estampage d'encres : un gris neutre du document
    const std::array<float, 4> mid = filterColor(DocumentColor{.format = cmyk}, {.5f, .5f, .5f});
    const auto emb = run(cmyk, dark, dark, rgb, [](FloatImage& px, int w, int h, int, int) { emboss(px, w, h, 135, 3, 100); });
    for (int k = 0; k < 4; ++k) CHECK(near(emb[20][k], mid[k], 1e-3f));
    // Facettes : toutes les encres prennent le même quadrant, choisi sur la luminance
    const auto fac = run(cmyk, dark, pale, byLuma([](FloatImage& px, const std::vector<float>& l, int w, int h, int, int) { facet(px, l, w, h); }));
    CHECK(near(fac[12][3], .5f) && near(fac[12][0], .2f) && near(fac[11][3], .05f) && near(fac[11][2], .2f));
    // Extrusion : un côté sombre garde a et b en Lab, et prend de l'encre en CMJN
    ExtrudeSpec ex;
    ex.pyramids = true, ex.size = 24, ex.depth = 200, ex.levelBased = false, ex.seed = 1;
    const FilterExact extruded{FilterSamples::Together, [ex](FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int, int) { extrude(px, black, c, w, h, ex); }, {}};
    const auto el = run(lab, {.5f, .7f, .3f, 1}, {.5f, .7f, .3f, 1}, extruded), ei = run(cmyk, dark, dark, extruded);
    bool darker = false;
    for (int x = 0; x < 24; ++x) {
        CHECK(near(el[x][1], .7f) && near(el[x][2], .3f));
        darker = darker || (el[x][0] < .49f && ei[x][3] > .51f && ei[x][0] > .21f);
    }
    CHECK(darker);
    // Peinture à l'huile : un aplat reste un aplat, dans tous les modes
    OilSpec oil;
    oil.lighting = false;
    const FilterExact painted{FilterSamples::Together, [oil](FloatImage& px, FloatImage& black, const DocumentColor& c, int w, int h, int x0, int y0) { oilPaint(px, black, c, w, h, x0, y0, oil); }, {}};
    const auto oi = run(cmyk, dark, dark, painted)[9], ol = run(lab, {.5f, .7f, .3f, 1}, {.5f, .7f, .3f, 1}, painted)[9];
    CHECK(near(oi[0], .2f, 1e-4f) && near(oi[3], .5f, 1e-4f) && near(ol[1], .7f, 1e-4f));
    // Réduction du bruit : en Lab, la clarté et la chrominance sont déjà séparées ; un aplat ne bouge pas
    const DenoiseSpec dn;
    const FilterExact denoise{FilterSamples::Together, [dn](FloatImage& px, FloatImage&, const DocumentColor& c, int w, int h, int x0, int y0) {
                                  reduceNoise(px, w, h, x0, y0, dn, c.format.mode == ColorMode::Lab);
                              }, ColorMode::Cmyk};
    const auto nl = run(lab, {.5f, .7f, .3f, 1}, {.5f, .7f, .3f, 1}, denoise)[9];
    CHECK(near(nl[0], .5f, 1e-4f) && near(nl[1], .7f, 1e-4f) && near(nl[2], .3f, 1e-4f));
    // Médiane : le rang exact, comme un tri direct du disque, au-delà de 256 niveaux
    FloatImage m(31 * 23 * 4, 1);
    for (size_t i = 0; i < m.size(); ++i)
        if (i % 4 != 3) m[i] = .4f + static_cast<float>(i * 7919 % 1013) * 1e-4f;
    const FloatImage before = m;
    median(m, 31, 23, 4, -1, true);
    for (const auto [x, y] : {std::pair{0, 0}, std::pair{30, 0}, std::pair{15, 11}, std::pair{3, 22}, std::pair{30, 22}, std::pair{17, 5}})
        for (int c = 0; c < 3; ++c) {
            std::vector<float> disc;
            for (int dy = -4; dy <= 4; ++dy)
                for (int dx = -4; dx <= 4; ++dx)
                    if (dx * dx + dy * dy <= 20) disc.push_back(before[static_cast<size_t>((std::clamp(y + dy, 0, 22) * 31 + std::clamp(x + dx, 0, 30)) * 4 + c)]);
            std::nth_element(disc.begin(), disc.begin() + static_cast<std::ptrdiff_t>(disc.size() / 2), disc.end());
            CHECK(m[static_cast<size_t>((y * 31 + x) * 4 + c)] == disc[disc.size() / 2]);
        }
    // Halo : une valeur 32 bits au-delà du blanc n'est pas ramenée vers lui
    for (const auto& p : run(rgb32, {4, 0, 0, 1}, {4, 0, 0, 1}, rgb, [](FloatImage& px, int w, int h, int, int) { lensFlare(px, w, h, 100, .5f, .5f, FlareLens{}); }))
        CHECK(p[0] == 4 && p[1] >= 0 && p[1] <= 1);
    // Correction de l'objectif : le vignetage éclaircit les encres et laisse a et b
    LensCorrection lc;
    lc.vignetteAmount = 100;
    const auto li = run(cmyk, dark, dark, lensExact(lc)), ll = run(lab, {.5f, .7f, .3f, 1}, {.5f, .7f, .3f, 1}, lensExact(lc));
    CHECK(li[0][3] < .49f && li[0][0] < .2f && ll[0][0] > .51f && near(ll[0][1], .7f, 1e-4f) && near(ll[0][2], .3f, 1e-4f));
    // Fluidité : les pixels déplacés gardent la finesse du document, les autres leur valeur au bit près
    Document d = exactDocument(rgb16, {{.5f, .5f, .5f, 1}}, 64, 16);
    std::vector<float> ramp;
    for (int i = 0; i < 64 * 16; ++i) ramp.insert(ramp.end(), {.5f + static_cast<float>(i % 64) * 1e-4f, .5f, .5f, 1});
    writeNative(d.layer(0).pixels, d.color, d.bounds(), ramp.data());
    LiquifyField field(d.bounds(), 2);
    LiquifyBrush brush;
    brush.size = 12;
    field.strokeBegin(brush, 20, 8, 1);
    field.strokeSegment(brush, 20, 8, 26, 8, 1, 1);
    const float was = exactAt(d.layer(0), d.color, 60, 8)[0], at24 = exactAt(d.layer(0), d.color, 24, 8)[0];
    CHECK(!liquifyLayer(d.layer(0), {}, field, true).empty());
    const float now = exactAt(d.layer(0), d.color, 24, 8)[0];
    CHECK(exactAt(d.layer(0), d.color, 60, 8)[0] == was && now < at24 - 1e-5f && now > .5f + 1e-3f);
    // Couleur d'un outil dans le document : encres, gris, lumière linéaire
    CHECK(near(filterColor(DocumentColor{.format = {ColorMode::Grayscale, SampleType::U16}}, {.5f, .5f, .5f})[2], .5f, 1e-4f));
    CHECK(near(filterColor(DocumentColor{.format = rgb32}, {.5f, 1, 0})[0], srgbToLinear(.5f), 1e-5f));
}

static void testFilterReach()
{
    // Un calque de 30 × 10 qui dépasse de 10 px à gauche et à droite d'un document de 10 × 10 : le flou le suit hors du
    // document et le bord du document lit les vrais pixels ; avec une sélection, seule la sélection change (PhotoCraft)
    const Rect doc{0, 0, 10, 10};
    const auto make = [] {
        img::Plane l;
        l.x = -10;
        l.pixels.fillRect({0, 0, 30, 10}, {0, 0, 0, 255});
        l.pixels.fillRect({0, 0, 9, 10}, {255, 255, 255, 255});
        return l;
    };
    const auto blur = [](FloatImage& px, int w, int h, int x0, int) {
        CHECK(w == 30 && h == 10 && x0 == -10);
        img::boxBlur(px, w, h, 2);
    };
    img::Plane l = make();
    CHECK((img::applyFilter(l, doc, img::Mask(), false, blur, false, img::FilterReach::Layer) == Rect{-10, 0, 30, 10}));
    CHECK(l.pixelAt(-2, 5).r == 153 && l.pixelAt(0, 5).r == 51 && l.pixelAt(-10, 5).r == 255);
    l = make();
    CHECK((img::applyFilter(l, doc, img::Mask::rect(10, 10, {0, 0, 4, 10}), false, blur, false, img::FilterReach::Layer) == doc));
    CHECK(l.pixelAt(-2, 5).r == 255 && l.pixelAt(0, 5).r == 51);
    l = make();
    CHECK((img::applyFilter(l, doc, img::Mask(), false, blur, false, img::FilterReach::Source) == doc));
    CHECK(l.pixelAt(-2, 5).r == 255 && l.pixelAt(0, 5).r == 51);
    // Positions et trames données dans le repère du document : même résultat quand l'image s'agrandit
    const auto scene = [](int left) {
        FloatImage px(static_cast<size_t>(40 + left) * 30 * 4, 1.0f);
        for (int y = 0; y < 30; ++y)
            for (int x = 0; x < 40 + left; ++x)
                for (size_t c = 0; c < 3; ++c) px[static_cast<size_t>(y * (40 + left) + x) * 4 + c] = ((x - left + 400) / 5 + y / 5) % 2 ? 0.8f : 0.3f;
        return px;
    };
    const float angles[3] = {108, 162, 90};
    const std::function<void(FloatImage&, int, int)> positioned[] = {
        [&](FloatImage& px, int w, int x0) { img::colorHalftone(px, w, 30, 4, angles, x0, 0); },
        [&](FloatImage& px, int w, int x0) { img::tiltShift(px, w, 30, 4, 0.5f, 0.5f, 90, 0.1f, 0.3f, {-x0, 0, 40, 30}); },
        [&](FloatImage& px, int w, int x0) { img::irisBlur(px, w, 30, {img::IrisPin{}}, {-x0, 0, 40, 30}); },
        [&](FloatImage& px, int w, int x0) { img::fieldBlur(px, w, 30, {img::FieldPin{}}, {-x0, 0, 40, 30}); },
        [&](FloatImage& px, int w, int x0) { img::lensFlare(px, w, 30, 100, 0.4f, 0.4f, img::FlareLens{}, {-x0, 0, 40, 30}); },
        [&](FloatImage& px, int w, int x0) { img::lightingEffects(px, w, 30, img::LightingSpec{}, {-x0, 0, 40, 30}); },
    };
    for (const auto& f : positioned) {
        FloatImage small = scene(0), wide = scene(15);
        f(small, 40, 0);
        f(wide, 55, -15);
        float worst = 0; // le bord gauche diffère : l'image agrandie y lit les vrais voisins
        for (int y = 0; y < 30; ++y)
            for (int x = 20; x < 40; ++x)
                for (size_t c = 0; c < 3; ++c) worst = std::max(worst, std::abs(small[static_cast<size_t>(y * 40 + x) * 4 + c] - wide[static_cast<size_t>(y * 55 + x + 15) * 4 + c]));
        CHECK(worst < 0.004f);
    }
}

static void testDisplace()
{
    // Carte grise moyenne : rien ne bouge ; carte rouge pleine à 100 % : chaque pixel lit 127 px à droite, (255 − 128)
    // / 128 de 128 px ; niveau 160 : 32 px, noir : 128 px à gauche (PhotoCraft)
    const int w = 300, h = 4;
    img::FloatImage px(static_cast<size_t>(w * h) * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &px[static_cast<size_t>(y * w + x) * 4];
            p[0] = static_cast<float>(x) / static_cast<float>(w);
            p[1] = p[2] = 0;
            p[3] = 1;
        }
    const img::FloatImage orig = px;
    img::FloatImage grey(4 * 4, 128 / 255.0f); // le niveau 128 est le zéro
    img::displace(px, w, h, {0, 0, w, h}, 100, 100, true, false, grey, 2, 2);
    CHECK(std::abs(px[(2 * w + 50) * 4] - orig[(2 * w + 50) * 4]) < 1e-5f);
    img::FloatImage red(4 * 4, 128 / 255.0f);
    for (size_t i = 0; i < red.size(); i += 4) red[i] = 1;
    px = orig;
    img::displace(px, w, h, {0, 0, w, h}, 100, 100, true, false, red, 2, 2);
    CHECK(std::abs(px[(2 * w + 50) * 4] - orig[(2 * w + 177) * 4]) < 1e-4f);
    for (const auto& [level, from] : {std::pair{160, 232}, std::pair{0, 72}}) {
        for (size_t i = 0; i < red.size(); i += 4) red[i] = level / 255.0f;
        px = orig;
        img::displace(px, w, h, {0, 0, w, h}, 100, 100, true, false, red, 2, 2);
        CHECK(std::abs(px[(2 * w + 200) * 4] - orig[static_cast<size_t>(2 * w + from) * 4]) < 1e-4f);
    }
}

static void testColorRange()
{
    // Rouge, vert, gris 50 %, transparent ; échantillon rouge, tolérance 40 : seul le rouge est pris
    const uint8_t px[16] = {255, 0, 0, 255, 0, 255, 0, 255, 128, 128, 128, 255, 0, 0, 0, 0};
    img::ColorRangeOptions o;
    const float red[3] = {1, 0, 0};
    o.range = img::LabRange::point(img::srgbToLab(red));
    std::vector<uint8_t> c = img::colorRange(px, 4, 1, 16, o);
    CHECK(c[0] == 255 && c[1] == 0 && c[2] == 0 && c[3] == 0);
    o.invert = true;
    c = img::colorRange(px, 4, 1, 16, o);
    CHECK(c[0] == 0 && c[1] == 255);
    // Rouges : le rouge pur entier, le gris rien ; Tons moyens : le gris 128
    o = {};
    o.select = img::RangeSelect::Reds;
    c = img::colorRange(px, 4, 1, 16, o);
    CHECK(c[0] == 255 && c[1] == 0 && c[2] == 0);
    o.select = img::RangeSelect::Midtones;
    o.fuzziness = 20;
    c = img::colorRange(px, 4, 1, 16, o);
    CHECK(c[2] == 255);
    // Couverture Lab : une moitié de la tolérance donne la moitié (B-spline quadratique), au-delà rien
    const img::LabRange zero = img::LabRange::point({50, 0, 0});
    CHECK(img::labRangeCoverage8({50, 0, 0}, zero, 40) == 1.0f);
    CHECK(img::labRangeCoverage8({50, 40, 0}, zero, 40) == 0.0f);
    // Ajouter à l'échantillon agrandit la boîte ; soustraire une valeur intérieure resserre le bord le plus proche
    img::LabRange r = zero.grow({60, 10, 0});
    CHECK(r.hi[0] == 60 && r.hi[1] == 10 && r.lo[0] == 50);
    r = r.subtract({52, 5, 0}, 40);
    CHECK(r.lo[0] == 52);
}

static void testApplyImage()
{
    // Produit à 100 % d'une source gris 50 % sur un calque blanc opaque : gris 50 %
    img::Plane l;
    l.pixels.fillRect({0, 0, 4, 4}, {255, 255, 255, 255});
    std::vector<std::array<float, 3>> src(16, {0.5f, 0.5f, 0.5f});
    img::ApplyBlend b;
    img::applyImage(l, {0, 0, 4, 4}, img::Mask(), src, 4, b, 1.0f, false);
    img::Rgba8 p = l.pixelAt(1, 1);
    CHECK(p.r >= 127 && p.r <= 128 && p.a == 255);
    // Sur un calque vide, n'importe quel mode copie la source (l'alpha croît par superposition)
    img::Plane e;
    e.pixels.fillRect({0, 0, 4, 4}, {0, 0, 0, 0});
    std::vector<std::array<float, 3>> red(16, {1, 0, 0});
    img::applyImage(e, {0, 0, 4, 4}, img::Mask(), red, 4, b, 1.0f, false);
    p = e.pixelAt(2, 2);
    CHECK(p.r == 255 && p.g == 0 && p.a == 255);
    // Conserver la transparence : un pixel transparent ne change pas
    img::Plane t;
    t.pixels.fillRect({0, 0, 4, 4}, {0, 0, 0, 0});
    img::applyImage(t, {0, 0, 4, 4}, img::Mask(), red, 4, b, 1.0f, true);
    CHECK(t.pixelAt(2, 2).a == 0);
    // Ajout à l'échelle 2 : le quotient est tronqué, (50 + 255) / 2 = 152 ; avec une sélection il est arrondi (PhotoCraft)
    img::ApplyBlend mean{img::ApplyBlend::Kind::Add, img::BlendMode::Normal, 2, 0};
    std::vector<std::array<float, 3>> white(16, {1, 1, 73 / 255.0f});
    for (const bool masked : {false, true}) {
        img::Plane q;
        q.pixels.fillRect({0, 0, 4, 4}, {50, 50, 255, 255});
        img::applyImage(q, {0, 0, 4, 4}, masked ? img::Mask::rect(4, 4, {0, 0, 4, 4}) : img::Mask(), white, 4, mean, 1.0f, false);
        CHECK(q.pixelAt(1, 1).r == (masked ? 153 : 152) && q.pixelAt(1, 1).b == 164);
    }
    // « Masque… » dose l'effet ; un masque de fusion prend le quotient arrondi (PhotoCraft)
    {
        std::vector<float> weight(16, 0.0f);
        weight[5] = 1;
        img::Plane q;
        q.pixels.fillRect({0, 0, 4, 4}, {50, 50, 50, 255});
        img::applyImage(q, {0, 0, 4, 4}, img::Mask(), red, 4, {img::ApplyBlend::Kind::Mode, img::BlendMode::Normal}, 1.0f, false, &weight);
        CHECK((q.pixelAt(1, 1) == img::Rgba8{255, 0, 0, 255}) && (q.pixelAt(2, 1) == img::Rgba8{50, 50, 50, 255}));
        img::applyImage(q, {2, 2, 2, 2}, img::Mask(), white, 4, mean, 1.0f, true, nullptr, true);
        CHECK(q.pixelAt(3, 3).r == 153);
        const std::vector<float> c = img::calculations(std::vector<float>(16, 1.0f), std::vector<float>(16, 0.25f), {img::ApplyBlend::Kind::Mode, img::BlendMode::Normal}, 1, &weight);
        CHECK(c[5] == 1 && c[6] == 0.25f);
    }
    // Atténuer dans un mode : la sélection de l'opération dose le résultat, hors d'elle rien ne change (PhotoCraft)
    img::Plane was, now, faded;
    was.pixels.fillRect({0, 0, 4, 1}, {100, 100, 100, 255});
    now = was;
    now.pixels.fillRect({0, 0, 2, 1}, {200, 200, 200, 255});
    img::fadePixels(faded, was, now, 255, img::BlendMode::Multiply, img::Mask::rect(4, 1, {0, 0, 2, 1}));
    CHECK(faded.pixelAt(0, 0).r == 78 && faded.pixelAt(3, 0).r == 100);
    // Ajout, échelle 2, décalage 0 : (0,5 + 0,5) / 2 = 0,5 ; Soustraction décalage 128 : (0,5 − 0,5) + 128/255
    img::ApplyBlend add{img::ApplyBlend::Kind::Add, img::BlendMode::Normal, 2, 0};
    CHECK(std::abs(img::applyBlend(add, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f})[0] - 0.5f) < 1e-4f);
    // Gris : le blanc reste blanc, le rouge pur donne le gris de Photoshop (environ 0,5, gamma 2,2)
    CHECK(std::abs(img::grayOf({1, 1, 1}) - 1) < 1e-3f && img::grayOf({0, 0, 0}) == 0);
    CHECK(std::abs(img::grayOf({1, 0, 0}) - std::pow(0.2225f, 1 / 2.2f)) < 1e-3f);
    // Opérations : Produit de 0,5 sur 0,5 à 100 % → 0,25 ; à 50 % → 0,375
    const std::vector<float> half(4, 0.5f);
    img::ApplyBlend mul;
    CHECK(std::abs(img::calculations(half, half, mul, 1)[0] - 0.25f) < 1e-4f);
    CHECK(std::abs(img::calculations(half, half, mul, 0.5f)[0] - 0.375f) < 1e-4f);
    img::ApplyBlend sub{img::ApplyBlend::Kind::Subtract, img::BlendMode::Normal, 1, 128};
    CHECK(std::abs(img::applyBlend(sub, {0.5f, 0.5f, 0.5f}, {0.5f, 0.5f, 0.5f})[0] - 128 / 255.0f) < 1e-4f);
    // Les autres modes : les valeurs du document, une encre se mêlant en ton (règle de PhotoCraft)
    const auto flat = [](img::PixelFormat f, std::initializer_list<float> v) {
        img::FlatImage im;
        im.allocate(70, 2, f);
        for (size_t i = 0; i < im.pixels(); ++i)
            for (size_t c = 0; c < v.size(); ++c) img::writeSample(im.at(i), f.sample, static_cast<int>(c), v.begin()[c]);
        return img::documentFromFlat(im, "Fond", "Calque");
    };
    const auto near = [](float x, float y) { return std::abs(x - y) < 2e-4f; };
    const img::PixelFormat cmyk{img::ColorMode::Cmyk, img::SampleType::U16};
    img::Document inks = flat(cmyk, {0.2f, 0.4f, 0, 0.5f, 1}), other = flat(cmyk, {0.5f, 0, 0.1f, 0.5f, 1});
    const auto pixel = [](const img::Document& d) {
        std::array<float, 5> px{};
        img::readNative(d.layer(0).pixels, d.color, {66, 1, 1, 1}, px.data());
        return px;
    };
    CHECK(near(img::sourcePlanes(inks, -1, 2, false).planes[0][5], 0.6f) && near(img::sourcePlanes(inks, 0, 0, true).planes[1][5], 0.6f));
    img::applyImage(inks.layer(0), inks.color, inks.bounds(), img::Mask(), img::sourcePlanes(other, -1, 0, false), 70, mul, 1, false);
    std::array<float, 5> px = pixel(inks);
    CHECK(near(px[0], 0.6f) && near(px[1], 0.4f) && near(px[2], 0.1f) && near(px[3], 0.75f) && px[4] == 1);
    // Une composite CMJN sur du gris 16 bits : le Cyan en ton, assombri par le Noir
    img::Document gray = flat({img::ColorMode::Grayscale, img::SampleType::U16}, {0.8f, 1});
    img::applyImage(gray.layer(0), gray.color, gray.bounds(), img::Mask(), img::sourcePlanes(other, -1, 0, false), 70, {img::ApplyBlend::Kind::Mode, img::BlendMode::Normal}, 1, true);
    CHECK(near(pixel(gray)[0], 0.25f));
    // Masque et couche alpha : luminosité des encres, moyenne des plans ailleurs ; une encre se lit et se mêle en ton
    const std::array<float, 4> seen = img::pixelToRgba(cmyk, std::array<float, 5>{0.5f, 0, 0.1f, 0.5f, 1}.data(), nullptr);
    CHECK(near(img::maskSource(other, -1, 0, false)[0], 0.299f * seen[0] + 0.587f * seen[1] + 0.114f * seen[2]));
    const img::Document lab = flat({img::ColorMode::Lab, img::SampleType::F32}, {0.9f, 0.3f, 0.6f, 1});
    CHECK(near(img::maskSource(lab, -1, 0, true)[0], 0.4f) && near(img::grayPlane(lab, 0, 1, false)[0], 0.9f));
    img::AlphaChannel spot;
    spot.spot = true;
    spot.plane.pixels.fillRect({0, 0, 70, 2}, {51, 51, 51, 255});
    other.channels.push_back(spot);
    CHECK(near(img::grayPlane(other, -1, img::kSourceAlpha, false)[3], 0.8f));
    img::applyImage(other.channels[0].plane, other.bounds(), img::Mask(), std::vector<std::array<float, 3>>(140, {0.5f, 0.5f, 0.5f}), 70, mul, 1, true, nullptr, true, true);
    CHECK(other.channels[0].plane.pixelAt(3, 1).r == 153);
}

// Sélectionner et masquer (règles de PhotoCraft, matting.rs) : contour progressif, décalage, contraste, filtre guidé,
// pinceau d'amélioration du contour, bande du contour, décontamination, retouches de l'espace de travail
static void testRefineEdge()
{
    // Contour progressif : σ mesuré, interpolé, puis un demi par pixel au-delà de 4
    {
        RefineParams p;
        p.feather = 1;
        CHECK(std::abs(p.featherSigma() - 1.07f) < 1e-5f);
        p.feather = 3;
        CHECK(std::abs(p.featherSigma() - (1.79f + (4.07f - 1.79f) / 2)) < 1e-5f);
        p.feather = 10;
        CHECK(std::abs(p.featherSigma() - 7.07f) < 1e-5f);
        p.shiftEdge = 100;
        CHECK(std::abs(p.shiftOdds() - 49) < 1e-3f);
    }
    // Décaler le contour : les chances d'un pixel à demi couvert × 49 (98 %), ÷ 49 (2 %) ; 0 et 1 ne bougent pas
    {
        const std::vector<float> m{0.0f, 0.5f, 1.0f};
        RefineParams p;
        p.shiftEdge = 100;
        auto out = refineBuffer(nullptr, m, 3, 1, p);
        CHECK(out[0] == 0 && std::abs(out[1] - 0.98f) < 1e-4f && out[2] == 1);
        p.shiftEdge = -100;
        out = refineBuffer(nullptr, m, 3, 1, p);
        CHECK(std::abs(out[1] - 0.02f) < 1e-4f);
        // Contraste seul à 50 % : les chances à la puissance cinq
        p = {};
        p.contrast = 50;
        out = refineBuffer(nullptr, {0.25f}, 1, 1, p);
        CHECK(std::abs(out[0] - 1 / (1 + std::pow(3.0f, 5.0f))) < 1e-5f);
    }
    // Sans réglage, la sélection ne change pas
    const int w = 120, h = 40;
    Mask left = Mask::rect(w, h, {0, 0, 40, h});
    const QuickSampler gray = [](Rect r, std::vector<std::array<float, 4>>& out) { out.assign(static_cast<size_t>(r.w) * r.h, {0.5f, 0.5f, 0.5f, 1}); };
    CHECK(refineMask(gray, left, {}) == left);
    CHECK(refineMask(gray, Mask(w, h), {}).empty());
    // Contour progressif : un bord doux et symétrique
    {
        RefineParams p;
        p.feather = 4;
        const Mask soft = refineMask(gray, left, p);
        CHECK(soft.at(39, 10) > 128 && soft.at(39, 10) < 230 && soft.at(40, 10) > 25 && soft.at(40, 10) < 128);
        CHECK(std::abs(soft.at(39, 10) + soft.at(40, 10) - 255) <= 2);
        CHECK(soft.at(10, 10) == 255 && soft.at(80, 10) == 0);
    }
    // Rayon : le bord suit l'image. Image : un dégradé doux de 20 à 30 ; la sélection, nette en 25, s'adoucit le long du dégradé
    {
        std::vector<std::array<float, 3>> px(static_cast<size_t>(w) * h);
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) {
                const float t = std::clamp((x - 20) / 10.0f, 0.0f, 1.0f);
                px[static_cast<size_t>(y) * w + x] = {0.9f - 0.8f * t, 0.7f - 0.4f * t, 0.2f + 0.6f * t};
            }
        const QuickSampler image = [&px](Rect r, std::vector<std::array<float, 4>>& out) {
            out.resize(static_cast<size_t>(r.w) * r.h);
            for (int y = 0; y < r.h; ++y)
                for (int x = 0; x < r.w; ++x) {
                    const auto& q = px[static_cast<size_t>(y + r.y) * w + x + r.x];
                    out[static_cast<size_t>(y) * r.w + x] = {q[0], q[1], q[2], 1};
                }
        };
        RefineParams p;
        p.radius = 8;
        const Mask m = refineMask(image, Mask::rect(w, h, {0, 0, 25, h}), p);
        CHECK(m.at(10, 20) > 250 && m.at(40, 20) < 5);
        CHECK(m.at(22, 20) > m.at(25, 20) && m.at(25, 20) > m.at(28, 20)); // la transition suit le dégradé
        CHECK(m.at(23, 20) > 20 && m.at(23, 20) < 250 && m.at(27, 20) > 5 && m.at(27, 20) < 235);
        // Pinceau d'amélioration du contour : objet chaud (x < 40), mèches chaudes une colonne sur quatre de 60 à 84, fond bleu
        const auto strand = [](int x) { return x < 40 || (x >= 60 && x < 84 && x % 4 == 0); };
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x)
                px[static_cast<size_t>(y) * w + x] = strand(x) ? std::array<float, 3>{0.9f, 0.7f, 0.2f} : std::array<float, 3>{0.1f, 0.3f, 0.8f};
        p.radius = 4;
        const auto brush = EdgeBrush::make({{{{70, 2}, {70, 38}}, 30, true}}, {0, 0, w, h});
        CHECK(brush && brush->window() == 30 && brush->at(70, 20) > 0.99f && brush->at(100, 20) == 0);
        const Mask strands = refineMask(image, left, p, &*brush);
        CHECK(strands.at(64, 10) > 204 && strands.at(66, 10) < 3); // une mèche entre, le fond voisin non
        CHECK(refineMask(image, left, p).at(64, 10) == 0);
        // Un trait qui retire rend le bord d'origine dans la bande
        const auto restore = EdgeBrush::make({{{{40, 0}, {40, 40}}, 20, false}}, {0, 0, w, h});
        CHECK(restore && restore->at(40, 20) < -0.99f && restore->addedBounds().empty());
    }
    // Afficher le contour : la bande autour du bord, avec les traits du pinceau
    {
        const Mask band = edgeBand(left, 3, nullptr);
        CHECK(band.at(40, 10) == 255 && band.at(37, 10) == 255 && band.at(30, 10) == 0 && band.at(50, 10) == 0);
        const auto brush = EdgeBrush::make({{{{90, 20}}, 10, true}}, {0, 0, w, h});
        CHECK(edgeBand(left, 3, &*brush).at(90, 20) == 255);
        CHECK(edgeBand(Mask(w, h), 3, &*brush).empty()); // rien de sélectionné : rien
    }
    // Décontaminer : la frange (à demi sélectionnée) prend la couleur de l'objet voisin
    {
        Plane plane;
        plane.pixels.fillRect({0, 0, 60, 20}, {0, 0, 255, 255});
        plane.pixels.fillRect({0, 0, 30, 20}, {255, 0, 0, 255});
        std::vector<uint8_t> a(60 * 20, 0);
        for (int y = 0; y < 20; ++y)
            for (int x = 0; x < 60; ++x) a[static_cast<size_t>(y) * 60 + x] = x < 30 ? 255 : x < 33 ? 128 : 0;
        const Mask alpha = Mask::fromBytes(60, 20, a.data(), 60);
        decontaminate(plane, alpha, 0, 100);
        const Rgba8 fringe = plane.pixelAt(31, 10), inside = plane.pixelAt(10, 10), outside = plane.pixelAt(50, 10);
        CHECK(fringe.r > 200 && fringe.b < 60 && fringe.a == 255);
        CHECK(inside == (Rgba8{255, 0, 0, 255}) && outside == (Rgba8{0, 0, 255, 255}));
        Plane none;
        none.pixels.fillRect({0, 0, 60, 20}, {0, 0, 255, 255});
        decontaminate(none, alpha, 0, 0); // Quantité 0 : rien ne change
        CHECK(none.pixelAt(31, 10) == (Rgba8{0, 0, 255, 255}));
    }
    // Calque › Cache › Décontamination des couleurs : l'alpha du calque mène ; la frange bleue à demi transparente
    // prend le rouge de l'objet voisin, l'alpha ne change pas
    {
        Plane layer;
        layer.pixels.fillRect({0, 0, 30, 20}, {255, 0, 0, 255});
        layer.pixels.fillRect({30, 0, 3, 20}, {0, 0, 128, 128}); // bleu, alpha 128 (prémultiplié)
        const Rect changed = colorDecontaminate(layer, 4, 100, {0, 0, 60, 20});
        CHECK(!changed.empty());
        const Rgba8 f = layer.pixelAt(31, 10);
        CHECK(f.a == 128 && f.r > 100 && f.b < 30);
        CHECK(layer.pixelAt(10, 10) == (Rgba8{255, 0, 0, 255}));
        Plane opaque;
        opaque.pixels.fillRect({0, 0, 60, 20}, {0, 0, 255, 255});
        colorDecontaminate(opaque, 4, 100, {0, 0, 60, 20}); // rien de transparent : rien ne change
        CHECK(opaque.pixelAt(31, 10) == (Rgba8{0, 0, 255, 255}));
    }
    // Retouches de l'espace de travail, dans l'ordre
    {
        const auto samplerFor = [&gray](bool) { return gray; };
        SelectionEdit lasso;
        lasso.tool = SelectionEdit::Tool::Lasso;
        lasso.points = {{60, 0}, {100, 0}, {100, 40}, {60, 40}};
        Mask m = applyEdits(left, {lasso}, w, h, samplerFor);
        CHECK(m.at(10, 10) == 255 && m.at(80, 10) == 255 && m.at(50, 10) == 0);
        lasso.add = false;
        lasso.points = {{0, 0}, {20, 0}, {20, 40}, {0, 40}};
        CHECK(applyEdits(left, {lasso}, w, h, samplerFor).at(10, 10) == 0);
        SelectionEdit brush;
        brush.tool = SelectionEdit::Tool::Brush;
        brush.points = {{80, 20}};
        brush.size = 10;
        brush.hardness = 100;
        m = applyEdits(Mask(), {brush}, w, h, samplerFor);
        CHECK(m.width() == w && m.at(80, 20) == 255 && m.at(80, 23) == 255 && m.at(80, 24) > 240 && m.at(80, 24) < 255 && m.at(80, 26) == 0);
        brush.hardness = 0;
        const Mask soft = applyEdits(Mask(), {brush}, w, h, samplerFor);
        CHECK(soft.at(80, 20) > 230 && soft.at(80, 23) > 50 && soft.at(80, 23) < 110 && soft.at(80, 26) == 0);
        SelectionEdit invert, clear;
        invert.tool = SelectionEdit::Tool::Invert;
        clear.tool = SelectionEdit::Tool::Clear;
        CHECK(applyEdits(left, {invert, invert}, w, h, samplerFor) == left);
        m = applyEdits(left, {invert}, w, h, samplerFor);
        CHECK(m.at(10, 10) == 0 && m.at(80, 10) == 255);
        CHECK(applyEdits(left, {clear}, w, h, samplerFor).empty());
        CHECK(applyEdits(left, {clear, invert}, w, h, samplerFor).at(10, 10) == 255);
    }
    // Aperçu réduit : chaque pixel prend la plus forte couverture de son bloc
    {
        const Mask thin = Mask::rect(w, h, {41, 0, 1, h});
        const Mask r = reduceMask(thin, 4);
        CHECK(r.width() == 30 && r.height() == 10 && r.at(10, 5) == 255 && r.at(11, 5) == 0);
    }
}

static void testDeselectLayers()
{
    // Sélection › Désélectionner les calques (PhotoCraft) : plus aucun calque actif ni sélectionné
    img::Document d(10, 10);
    d.addLayer("A");
    d.addLayer("B");
    d.addLayer("C");
    d.setActive(1);
    d.setLayerSelected(2, true);
    d.deselectLayers();
    CHECK(!d.hasActive() && d.activeLayer() == nullptr && d.activeOrNone() == -1);
    CHECK(d.selectedLayers().empty() && d.selectedBlocks().empty());
    // Rien à associer, dupliquer ou inverser
    CHECK(d.groupSelected("G") < 0 && !d.duplicateSelected("copie") && !d.reverseSelected());
    CHECK(!d.hasActive() && d.layerCount() == 3);
    // L'historique garde l'absence de calque actif ; un état avec un calque actif le rend
    img::History h;
    h.reset(d, "Nouveau");
    d.setActive(0);
    CHECK(d.hasActive() && d.activeLayer()->name == "A");
    h.push(d, "Calque actif");
    CHECK(h.undo(d) && !d.hasActive());
    CHECK(h.redo(d) && d.hasActive() && d.activeLayer()->name == "A");
    // Un nouveau calque va en haut de la pile, hors de tout groupe, et devient actif (PhotoCraft)
    d.setActive(0);
    CHECK(d.groupSelected("G") >= 0); // pile : A (dans G), G, B, C
    d.setActive(0);
    d.deselectLayers();
    const int at = d.addLayer("D");
    CHECK(at == d.layerCount() - 1 && d.depth(at) == 0 && d.hasActive() && d.active() == at);
    // De même pour des calques posés (copiés d'un autre document)
    d.deselectLayers();
    img::Layer e;
    e.name = "E";
    CHECK(d.insertLayers({e}) && d.layer(d.layerCount() - 1).name == "E" && d.depth(d.layerCount() - 1) == 0);
    CHECK(d.hasActive() && d.activeLayer()->name == "E");
    // Choisir un calque le cible de nouveau, même celui qui était actif avant
    d.deselectLayers();
    d.setActive(d.active());
    CHECK(d.hasActive() && d.activeLayer()->name == "E");
}

static void testReverseLayers()
{
    // A, B, C sélectionnés : C, B, A ; le calque actif reste le même calque
    img::Document d(10, 10);
    d.addLayer("A");
    d.addLayer("B");
    d.addLayer("C");
    d.setActive(0);
    d.setLayerSelected(1, true);
    d.setLayerSelected(2, true);
    CHECK(d.reverseSelected());
    CHECK(d.layer(0).name == "C" && d.layer(1).name == "B" && d.layer(2).name == "A");
    CHECK(d.activeLayer()->name == "A");
    // Un groupe garde ses enfants : G (E) et F échangés
    img::Document g(10, 10);
    g.addLayer("E");
    g.addLayer("F");
    g.setActive(0);
    CHECK(g.groupSelected("G") >= 0);
    // pile : E (dans G), G, F
    const int gi = 1;
    CHECK(g.layer(gi).group && g.layer(0).depth == 1);
    g.setActive(gi);
    g.setLayerSelected(2, true);
    CHECK(g.reverseSelected());
    CHECK(g.layer(0).name == "F" && g.layer(0).depth == 0);
    CHECK(g.layer(1).name == "E" && g.layer(1).depth == 1 && g.layer(2).group);
    d.setActive(0);
    CHECK(!d.reverseSelected()); // un seul calque
}

static void testMatting()
{
    // Rouge pur à 50 % composé sur du noir : (128, 0, 0) droit → le cache noir rend le rouge pur
    img::Plane l;
    l.pixels.fillRect({0, 0, 4, 4}, {64, 0, 0, 128}); // prémultiplié : droit (128, 0, 0, 50 %)
    img::removeMatte(l, img::Matte::Black, img::Mask());
    img::Rgba8 p = l.pixelAt(1, 1);
    CHECK(p.a == 128 && p.r >= 127 && p.r <= 128 && p.g == 0);
    // Même rouge composé sur du blanc : droit (255, 128, 128) à 50 % → le cache blanc rend le rouge pur
    img::Plane w;
    w.pixels.fillRect({0, 0, 4, 4}, {128, 64, 64, 128});
    img::removeMatte(w, img::Matte::White, img::Mask());
    p = w.pixelAt(1, 1);
    CHECK(p.a == 128 && p.r >= 127 && p.g <= 1);
    // Frange : un carré bleu bordé d'un pixel blanc, sur fond transparent ; la bordure prend le bleu
    // un calque avec de la transparence autour
    img::Plane h;
    h.pixels.fillRect({2, 2, 10, 10}, {255, 255, 255, 255});
    h.pixels.fillRect({3, 3, 8, 8}, {0, 0, 255, 255});
    h.pixels.fillRect({0, 0, 14, 1}, {0, 0, 0, 0}); // agrandit le calque : pixels transparents autour
    h.pixels.fillRect({0, 13, 14, 1}, {0, 0, 0, 0});
    img::defringe(h, 1, img::Mask());
    p = h.pixelAt(2, 6);
    CHECK(p.a == 255 && p.b == 255 && p.r == 0);
    p = h.pixelAt(6, 6);
    CHECK(p.b == 255 && p.r == 0);
}

static void testStrokeBand()
{
    // Carré 20..40 : Intérieur 3 px, Extérieur 3 px, Centre 4 px (2 dehors, 2 dedans), le bord du document
    // comme bord de sélection
    const img::Mask sq = img::Mask::rect(60, 60, {20, 20, 20, 20});
    const img::Mask in = img::strokeBand(sq, 3, 0);
    CHECK(in.at(20, 30) == 255 && in.at(22, 30) == 255 && in.at(23, 30) == 0 && in.at(19, 30) == 0);
    const img::Mask out = img::strokeBand(sq, 3, 2);
    CHECK(out.at(17, 30) == 255 && out.at(19, 30) == 255 && out.at(20, 30) == 0 && out.at(16, 30) == 0);
    const img::Mask mid = img::strokeBand(sq, 4, 1);
    CHECK(mid.at(18, 30) == 255 && mid.at(21, 30) == 255 && mid.at(17, 30) == 0 && mid.at(22, 30) == 0);
    const img::Mask frame = img::strokeBand(img::Mask::all(60, 60), 2, 0);
    CHECK(frame.at(0, 30) == 255 && frame.at(1, 30) == 255 && frame.at(2, 30) == 0 && frame.at(30, 30) == 0);
}

static void testAutoLevels()
{
    // Un dégradé gris de 50 à 200 : Ton et Contraste l'étirent sur 0..255 ; une dominante rouge (+30 en
    // rouge) : Contraste la garde, Ton l'efface sur les extrêmes, Couleur aussi sur les tons moyens
    img::Document d(151, 1);
    d.addLayer("L");
    for (int x = 0; x <= 150; ++x) d.layer(0).pixels.fillRect({x, 0, 1, 1}, {static_cast<uint8_t>(std::min(255, 50 + x + 30)), static_cast<uint8_t>(50 + x), static_cast<uint8_t>(50 + x), 255});
    const img::Adjustment tone = img::autoLevels(d.layer(0), d.bounds(), img::AutoLevels::Tone);
    CHECK(tone.kind == img::Adjustment::Kind::Levels);
    CHECK(std::abs(tone.levelsChannels[1].inBlack - 50 / 255.0f) < 0.01f && std::abs(tone.levelsChannels[1].inWhite - 200 / 255.0f) < 0.01f);
    CHECK(std::abs(tone.levelsChannels[0].inBlack - 80 / 255.0f) < 0.01f); // le rouge, étiré à part
    const img::Adjustment contrast = img::autoLevels(d.layer(0), d.bounds(), img::AutoLevels::Contrast);
    CHECK(contrast.levelsChannels[0].inBlack == contrast.levelsChannels[1].inBlack);
    CHECK(std::abs(contrast.levelsChannels[0].inBlack - 50 / 255.0f) < 0.01f && std::abs(contrast.levelsChannels[0].inWhite - 230 / 255.0f) < 0.01f);
    const img::Adjustment color = img::autoLevels(d.layer(0), d.bounds(), img::AutoLevels::Color);
    CHECK(color.levelsChannels[0].gamma != 1.0f || color.levelsChannels[1].gamma != 1.0f);
}

static void testMergeVisible()
{
    // Arrière-plan blanc, A rouge, B masqué, C bleu à moitié transparent : tout ce qui est visible va dans
    // l'arrière-plan, B reste
    img::Document d(4, 4);
    d.addLayer("Arrière-plan");
    d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    d.layer(0).background = true;
    d.addLayer("A");
    d.layer(1).pixels.fillRect({0, 0, 2, 2}, {255, 0, 0, 255});
    d.addLayer("B");
    d.layer(2).pixels.fillRect(d.bounds(), {0, 255, 0, 255});
    d.layer(2).visible = false;
    d.addLayer("C");
    d.layer(3).pixels.fillRect({1, 1, 2, 2}, {0, 0, 128, 128});
    CHECK(d.mergeVisible());
    CHECK(d.layerCount() == 2);
    CHECK(d.layer(0).background && d.layer(0).name == "Arrière-plan" && d.active() == 0);
    CHECK(d.layer(1).name == "B" && !d.layer(1).visible);
    CHECK((d.layer(0).pixelAt(0, 0) == img::Rgba8{255, 0, 0, 255}));
    CHECK((d.layer(0).pixelAt(3, 3) == img::Rgba8{255, 255, 255, 255}));
    const img::Rgba8 mixed = d.layer(0).pixelAt(1, 1); // rouge sous le bleu à moitié
    CHECK(mixed.r > 100 && mixed.r < 140 && mixed.b > 100 && mixed.a == 255);
    // Un seul calque visible : rien à fusionner
    img::Document one(2, 2);
    one.addLayer("Seul");
    one.addLayer("Masqué");
    one.layer(1).visible = false;
    CHECK(!one.mergeVisible());
    // Sans arrière-plan : le résultat garde la transparence et le nom du plus bas des calques visibles
    img::Document t(4, 4);
    t.addLayer("Bas");
    t.layer(0).pixels.fillRect({0, 0, 1, 1}, {10, 20, 30, 255});
    t.addLayer("Haut");
    t.layer(1).pixels.fillRect({3, 3, 1, 1}, {200, 0, 0, 255});
    CHECK(t.mergeVisible() && t.layerCount() == 1 && t.layer(0).name == "Bas" && !t.layer(0).background);
    CHECK(t.layer(0).pixelAt(2, 2).a == 0 && t.layer(0).pixelAt(3, 3).r == 200);
}

// Fusionner, aplatir, pixelliser sans passer par 8 bits
static void testExactMerge()
{
    const PixelFormat deep{ColorMode::Rgb, SampleType::U16}, real{ColorMode::Rgb, SampleType::F32};
    const std::vector<float> low{.5003f, .2f, .1f, 1}, over{.1234f, .6f, .9f, .5f};
    const auto mixed = [&](int k) { return (low[static_cast<size_t>(k)] + over[static_cast<size_t>(k)]) / 2; };
    Document d = exactDocument(deep, {low, over});
    CHECK(d.mergeDown(1) && d.layerCount() == 1);
    CHECK(near(exactAt(d.layer(0), d.color, 3, 3)[0], mixed(0)) && near(exactAt(d.layer(0), d.color, 3, 3)[2], mixed(2)));
    d = exactDocument(deep, {low, over});
    d.layer(0).background = true;
    CHECK(d.mergeVisible() && near(exactAt(d.layer(0), d.color, 3, 3)[0], mixed(0)));
    // Aplatir : sur du blanc, et sans borne en 32 bits
    d = exactDocument(real, {{6, .5f, 0, .5f}});
    d.flatten("fond");
    const auto flat = exactAt(d.layer(0), d.color, 3, 3);
    CHECK(near(flat[0], 3.5f) && near(flat[1], .75f) && near(flat[2], .5f) && flat[3] == 1);
    // Les encres se mélangent entre elles : pas d'aller-retour par le RVB
    d = exactDocument({ColorMode::Cmyk, SampleType::U16}, {{.2f, .4f, .6f, .1f, 1}, {.6f, .4f, .2f, .5f, .5f}});
    CHECK(d.mergeDown(1));
    const auto ink = exactAt(d.layer(0), d.color, 3, 3);
    CHECK(near(ink[0], .4f) && near(ink[1], .4f) && near(ink[2], .4f) && near(ink[3], .3f) && ink[4] == 1);
    // L'image fusionnée que lisent les fichiers, l'histogramme et les panneaux : mêmes valeurs
    float seen[5];
    d = exactDocument(deep, {low, over});
    mergedNative(d, {3, 3, 1, 1}, seen);
    CHECK(near(seen[0], mixed(0)) && near(seen[1], mixed(1)) && seen[3] == 1);
    CHECK(near(readSample(flatFromDocument(d).at(3), SampleType::U16, 0), mixed(0)));
    d = exactDocument({ColorMode::Cmyk, SampleType::U16}, {{.2f, .4f, .6f, .1f, 1}, {.6f, .4f, .2f, .5f, .5f}});
    mergedNative(d, {3, 3, 1, 1}, seen);
    CHECK(near(seen[0], .4f) && near(seen[2], .4f) && near(seen[3], .3f) && seen[4] == 1);
    // Gris : la seule couche décochée (7, comme l'écrit la boîte) laisse voir le calque de dessous
    d = exactDocument({ColorMode::Grayscale, SampleType::U16}, {{.2003f, 1}, {.8f, 1}});
    mergedNative(d, {3, 3, 1, 1}, seen);
    CHECK(near(seen[0], .8f));
    d.layer(1).advanced.excluded = 7;
    mergedNative(d, {3, 3, 1, 1}, seen);
    CHECK(near(seen[0], .2003f));
    // Un calque de remplissage pixellisé : sa couleur en lumière linéaire dans un document 32 bits
    d = exactDocument(real, {{0, 0, 0, 1}});
    auto fill = std::make_shared<FillContent>();
    fill->color = {188 / 255.f, 188 / 255.f, 188 / 255.f};
    d.layer(0).pixels = {};
    d.layer(0).fill = fill;
    rasterizeFill(d.layer(0), d.bounds());
    CHECK(!d.layer(0).fill && near(exactAt(d.layer(0), d.color, 3, 3)[0], srgbToLinear(188 / 255.f), 1e-4f));
}

static void testHistoryDropFrom()
{
    // Supprimer un état : lui et les suivants disparaissent, le document revient à l'état d'avant
    Document d(10, 10);
    d.addLayer("A");
    History h;
    h.reset(d, "Ouvrir");
    d.addLayer("B");
    h.push(d, "B");
    d.addLayer("C");
    h.push(d, "C");
    CHECK(h.count() == 3);
    CHECK(!h.dropFrom(0, d)); // le premier état reste
    CHECK(h.dropFrom(1, d));
    CHECK(h.count() == 1);
    CHECK(h.index() == 0);
    CHECK(d.layerCount() == 1);
}

static void testFitSize()
{
    // L'image tient dans la boîte, proportions gardées ; sans agrandissement une petite image ne bouge pas
    CHECK((fitSize(4000, 3000, 1000, 1000, false) == std::pair<int, int>{1000, 750}));
    CHECK((fitSize(3000, 4000, 1000, 1000, false) == std::pair<int, int>{750, 1000}));
    CHECK((fitSize(400, 300, 1000, 1000, false) == std::pair<int, int>{400, 300}));
    CHECK((fitSize(400, 300, 1000, 1000, true) == std::pair<int, int>{1000, 750}));
    CHECK((fitSize(1000, 1, 10, 10, false) == std::pair<int, int>{10, 1}));
}

static void testStackStats()
{
    using img::StackStat;
    const auto v = [](std::vector<float> x, StackStat s) { return img::stackValue(x, s); };
    CHECK(v({0.1f, 0.5f, 0.3f}, StackStat::Median) == 0.3f);
    CHECK(std::abs(v({0.1f, 0.5f, 0.3f, 0.9f}, StackStat::Median) - 0.4f) < 1e-6f); // moyenne des deux du milieu
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::Mean) - 0.3f) < 1e-6f);
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::Range) - 0.2f) < 1e-6f);
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::Summation) - 0.6f) < 1e-6f);
    // Variance, écart type, entropie, asymétrie, aplatissement : relevés de PhotoCraft dans Photoshop, à un niveau
    // près (statistiques d'échantillon codées par la courbe sRGB)
    {
        const StackStat five[] = {StackStat::Variance, StackStat::StandardDeviation, StackStat::Entropy, StackStat::Skewness, StackStat::Kurtosis};
        struct Case {
            std::vector<int> levels;
            std::array<int, 5> want; // −1 : pas relevé
        };
        const Case cases[] = {{{10, 20, 30, 40, 200}, {87, 151, 255, 255, 255}},
                              {{0, 50, 100, 150, 200}, {88, 151, 255, 0, 255}},
                              {{60, 90, 120}, {31, 96, 255, 0, 255}},
                              {{100, 100, 100, 100, 100}, {0, 0, 0, 0, 0}},
                              {{0, 0, 0, 0, 255}, {124, 179, 221, 255, 255}},
                              {{100, 110, 120, 130, 160}, {-1, 85, -1, 206, 255}},
                              {{155, 145, 135, 125, 95}, {-1, -1, -1, 0, 255}},
                              {{77}, {0, 0, 0, 0, 0}}};
        for (const Case& c : cases) {
            std::vector<float> x;
            for (int l : c.levels) x.push_back(l / 255.0f);
            for (size_t i = 0; i < 5; ++i)
                if (c.want[i] >= 0) CHECK(std::abs(v(x, five[i]) * 255 - c.want[i]) <= 1);
        }
        // Des couleurs égales à un arrondi près n'ont pas d'écart
        CHECK(v({0.5f, 0.5f + 6e-8f, 0.5f - 6e-8f}, StackStat::Skewness) == 0 && v({0.5f, 0.5f + 6e-8f}, StackStat::Kurtosis) == 0);
    }
    // Pile de trois images d'un pixel : seuls les échantillons visibles comptent
    const std::vector<std::vector<uint8_t>> frames{{10, 200, 30, 255}, {50, 100, 90, 255}, {0, 0, 0, 0}};
    std::vector<uint8_t> out = img::stackCombine(frames, 1, StackStat::Maximum);
    CHECK((out == std::vector<uint8_t>{50, 200, 90, 255}));
    out = img::stackCombine(frames, 1, StackStat::Mean);
    CHECK((out == std::vector<uint8_t>{30, 150, 60, 255}));
    out = img::stackCombine({{0, 0, 0, 0}}, 1, StackStat::Mean); // rien de visible : transparent
    CHECK((out == std::vector<uint8_t>{0, 0, 0, 0}));
    out = img::stackCombine({{64, 64, 64, 128}}, 1, StackStat::Mean); // valeurs déprémultipliées, résultat opaque
    CHECK((out == std::vector<uint8_t>{128, 128, 128, 255}));
}

static void testPathsToIllustrator()
{
    // Un triangle fermé et une courbe ouverte, document de 144 × 72 pixels à 144 ppp : 72 × 36 points
    img::Path tri;
    img::Subpath t;
    t.closed = true;
    t.knots = {img::Knot::corner(0, 0), img::Knot::corner(144, 0), img::Knot::corner(0, 72)};
    tri.subpaths.push_back(t);
    img::Path curve;
    img::Subpath c;
    c.op = img::PathOp::Subtract;
    img::Knot a = img::Knot::corner(0, 72);
    a.out = {72, 72};
    img::Knot b = img::Knot::corner(144, 0);
    b.in = {144, 36};
    b.smooth = true;
    c.knots = {a, b};
    curve.subpaths.push_back(c);
    std::string ai = img::pathsToIllustrator({&tri, &curve}, "a(b)", 144, 72, 144);
    CHECK(ai.find('\n') == std::string::npos); // fins de ligne CR seulement
    std::replace(ai.begin(), ai.end(), '\r', '\n');
    CHECK(ai.starts_with("%!PS-Adobe-2.0\n%%Creator: "));
    CHECK(ai.find("%%EndComments\n%%BeginProlog\n") != std::string::npos);
    CHECK(ai.find("0 i 0 J 0 j 1 w 4 M []0 d\n%%Note:\n%Adobe_Photoshop_Path_Begin") != std::string::npos);
    CHECK(ai.find("%%Title: (a_b_)\n") != std::string::npos);
    CHECK(ai.find("%%BoundingBox: 0 0 72 36\n") != std::string::npos);
    CHECK(ai.find("%%HiResBoundingBox: 0 0 72 36\n") != std::string::npos);
    // Triangle : y vers le haut, fermé (n), segments droits vers des sommets (L)
    CHECK(ai.find("0.0000 36.0000 m\n72.0000 36.0000 L\n0.0000 0.0000 L\n0.0000 36.0000 L\nn\n") != std::string::npos);
    // Courbe : soustraction, segment courbe vers un point lisse (c), ouverte (N)
    CHECK(ai.find("%AI3_Note:<< /operation /subtract >>\n1 XR\n0.0000 0.0000 m\n36.0000 0.0000 72.0000 18.0000 72.0000 36.0000 c\nN\n") != std::string::npos);
    CHECK(ai.ends_with("*U\n%Adobe_Photoshop_Path_End\n%%Trailer\n%%EOF"));
    // Limites du document : le cadre seul
    CHECK(img::pathsToIllustrator({}, "x", 144, 72, 144).find("%Adobe_Photoshop_Path_Begin") == std::string::npos);
}

// Fichiers à plat : TIFF, OpenEXR, Radiance HDR et PNG gris gardent le mode, la profondeur, le profil et la densité
static img::FlatImage flatSample(img::ColorMode mode, img::SampleType sample, bool alpha)
{
    img::FlatImage f;
    f.allocate(37, 21, {mode, sample});
    f.alpha = alpha;
    f.dpi = 300;
    const int n = f.format.colors();
    for (size_t i = 0; i < f.pixels(); ++i) {
        for (int c = 0; c < n; ++c) img::writeSample(f.at(i), sample, c, static_cast<float>((i * static_cast<size_t>(7 + c * 5)) % 256) / 255.f * (sample == img::SampleType::F32 ? 3.f : 1.f));
        img::writeSample(f.at(i), sample, n, alpha ? static_cast<float>(i % 5) / 4.f : 1.f);
    }
    return f;
}

static void testFlatImageFiles()
{
    using img::ColorMode;
    using img::SampleType;
    std::string error;
    for (const ColorMode mode : {ColorMode::Rgb, ColorMode::Grayscale, ColorMode::Cmyk, ColorMode::Lab})
        for (const SampleType sample : {SampleType::U8, SampleType::U16, SampleType::F32})
            for (const bool alpha : {false, true})
                for (const auto c : {img::TiffCompression::None, img::TiffCompression::Lzw, img::TiffCompression::Deflate, img::TiffCompression::PackBits}) {
                    if (mode == ColorMode::Lab && sample == SampleType::F32) continue; // écrit en 16 bits
                    img::FlatImage f = flatSample(mode, sample, alpha);
                    f.icc = img::IccProfile::builtin(mode == ColorMode::Cmyk ? "coated-cmyk" : mode == ColorMode::Lab ? "lab-d50" : mode == ColorMode::Rgb ? "adobe-rgb-compat" : "sgray")->bytes();
                    img::FlatImage back;
                    CHECK(img::decodeTiff(img::encodeTiff(f, c), back, error));
                    CHECK(back.format == f.format && back.alpha == alpha && back.width == 37 && back.height == 21);
                    CHECK(std::abs(back.dpi - 300) < 1e-6 && back.icc == f.icc);
                    if (mode == ColorMode::Lab && sample == SampleType::U16) { // a et b : le fichier a un pas de 1/256
                        bool near = true;
                        for (size_t i = 0; i < f.pixels(); ++i)
                            for (int k = 0; k < 4; ++k) near = near && std::abs(img::readSample(f.at(i), sample, k) - img::readSample(back.at(i), sample, k)) < 2.f / 65535.f;
                        CHECK(near);
                    } else {
                        CHECK(back.px == f.px);
                    }
                }
    // Une image bruitée plus grande : plusieurs bandes, table LZW pleine
    img::FlatImage big;
    big.allocate(700, 500, {ColorMode::Rgb, SampleType::U8});
    unsigned seed = 1;
    for (size_t i = 0; i < big.px.size(); ++i) big.px[i] = i % 4 == 3 ? 255 : static_cast<uint8_t>((seed = seed * 1103515245u + 12345u) >> (i % 1000 < 500 ? 16 : 28));
    img::FlatImage again;
    CHECK(img::decodeTiff(img::encodeTiff(big, img::TiffCompression::Lzw), again, error) && again.px == big.px);
    // Couches alpha du document : des échantillons de plus
    img::FlatImage extra = flatSample(ColorMode::Rgb, SampleType::U16, true);
    extra.extras.push_back({"Contour", std::vector<float>(extra.pixels(), 20001 / 65535.f)});
    CHECK(img::decodeTiff(img::encodeTiff(extra), again, error) && again.alpha && again.extras.size() == 1 && again.extras[0].a == extra.extras[0].a && again.px == extra.px);

    for (const ColorMode mode : {ColorMode::Rgb, ColorMode::Grayscale})
        for (const bool alpha : {false, true}) {
            const img::FlatImage f = flatSample(mode, SampleType::F32, alpha);
            img::FlatImage back;
            CHECK(img::decodeExr(img::encodeExr(f), back, error));
            CHECK(back.px == f.px && back.alpha == alpha && back.format == f.format); // au-delà de 1 compris
        }
    const img::FlatImage light = flatSample(ColorMode::Rgb, SampleType::F32, false);
    CHECK(img::decodeHdr(img::encodeHdr(light), again, error) && again.width == 37 && again.height == 21);
    bool close = true;
    for (size_t i = 0; i < light.pixels(); ++i) {
        float most = 0;
        for (int c = 0; c < 3; ++c) most = std::max(most, img::readSample(light.at(i), SampleType::F32, c));
        for (int c = 0; c < 3; ++c) close = close && std::abs(img::readSample(light.at(i), SampleType::F32, c) - img::readSample(again.at(i), SampleType::F32, c)) <= most / 128.f;
    }
    CHECK(close); // un exposant commun : 8 bits de précision relative

    // Fichiers abîmés : refusés ou incomplets, jamais une lecture hors des données
    for (const std::vector<uint8_t>& whole : {img::encodeTiff(big, img::TiffCompression::Lzw), img::encodeExr(light), img::encodeHdr(light)})
        for (size_t cut = 1; cut < 40; ++cut) {
            std::vector<uint8_t> part(whole.begin(), whole.begin() + static_cast<std::ptrdiff_t>(whole.size() * cut / 40));
            img::FlatImage out;
            if (img::isTiff(part)) img::decodeTiff(part, out, error);
            else if (img::isExr(part)) CHECK(!img::decodeExr(part, out, error) && !error.empty());
            else if (img::isHdr(part)) CHECK(!img::decodeHdr(part, out, error) && !error.empty());
            std::vector<uint8_t> bad = whole;
            for (size_t k = 8 + cut; k < bad.size(); k += 97 + cut) bad[k] = static_cast<uint8_t>(bad[k] ^ (31 * cut));
            if (img::isTiff(bad)) img::decodeTiff(bad, out, error);
            else if (img::isExr(bad)) img::decodeExr(bad, out, error);
            else img::decodeHdr(bad, out, error);
        }

    // Orientation : 6, à tourner d'un quart de tour à droite
    img::FlatImage turned;
    turned.allocate(2, 1, {ColorMode::Grayscale, SampleType::U8});
    turned.px = {10, 255, 20, 255};
    turned.turnUpright(6);
    CHECK(turned.width == 1 && turned.height == 2 && turned.px == (std::vector<uint8_t>{10, 255, 20, 255}));
    turned.turnUpright(8);
    CHECK(turned.width == 2 && turned.px == (std::vector<uint8_t>{10, 255, 20, 255}));
    const std::vector<uint8_t> png = img::encodeGrayAlphaPng(flatSample(ColorMode::Grayscale, SampleType::U16, true));
    CHECK(png.size() > 40 && png[24] == 16 && png[25] == 4);
}

// Le document d'une image à plat garde ses valeurs, et son fichier les rend telles quelles
static void testFlatImageDocument()
{
    using img::ColorMode;
    using img::SampleType;
    img::FileTraits tiff;
    tiff.cmyk = tiff.lab = tiff.deep16 = tiff.deep32 = true;
    for (const ColorMode mode : {ColorMode::Rgb, ColorMode::Grayscale, ColorMode::Cmyk, ColorMode::Lab})
        for (const SampleType sample : {SampleType::U8, SampleType::U16, SampleType::F32}) {
            img::FlatImage f = flatSample(mode, sample, true);
            img::writeSample(f.at(3), sample, f.format.colors(), 0.5f);
            const img::Document d = img::documentFromFlat(f, "Arrière-plan", "Calque 0");
            CHECK(d.color.format == f.format && d.resolution == 300 && !d.layer(0).background && d.layer(0).name == "Calque 0");
            const img::FlatImage back = img::forFile(d, tiff);
            CHECK(back.format == f.format && back.alpha);
            if (!f.format.plainRgb8()) CHECK(back.px == f.px); // un RVB 8 bits passe par l'image prémultipliée
        }
    img::FlatImage opaque = flatSample(ColorMode::Cmyk, SampleType::U16, false);
    opaque.extras.push_back({{}, std::vector<float>(opaque.pixels(), 200 / 255.f)});
    img::Document d = img::documentFromFlat(opaque, "Arrière-plan", "Calque 0");
    CHECK(d.layer(0).background && d.channels.size() == 1 && d.channels[0].name == "Alpha 1" && d.channels[0].plane.value(5, 5) == 200);
    // CMJN vers un format qui ne le garde pas : sRVB étiqueté, aux valeurs du profil
    const img::FlatImage rgb = img::forFile(d, {});
    CHECK(rgb.format == (img::PixelFormat{ColorMode::Rgb, SampleType::U8}) && rgb.icc == img::IccProfile::builtin("srgb")->bytes() && !rgb.alpha);
    const std::array<float, 3> want = img::cmykToRgb({img::readSample(opaque.at(9), SampleType::U16, 0), img::readSample(opaque.at(9), SampleType::U16, 1), img::readSample(opaque.at(9), SampleType::U16, 2),
                                                      img::readSample(opaque.at(9), SampleType::U16, 3)});
    for (int c = 0; c < 3; ++c) CHECK(std::abs(img::readSample(rgb.at(9), SampleType::U8, c) - want[static_cast<size_t>(c)]) < 0.02f);
    // Sans transparence : sur du blanc ; sans profil : en sRVB, sans étiquette
    img::FlatImage clear = flatSample(ColorMode::Rgb, SampleType::U16, true);
    clear.icc = img::IccProfile::builtin("adobe-rgb-compat")->bytes();
    img::FileTraits bmp;
    bmp.alpha = bmp.icc = false;
    const img::FlatImage white = img::forFile(img::documentFromFlat(clear, "a", "b"), bmp);
    CHECK(!white.alpha && white.icc.empty() && white.format.sample == SampleType::U8);
    CHECK(img::readSample(white.at(0), SampleType::U8, 0) > 0.99f); // pixel transparent
    // Un document sans profil est étiqueté : sRVB, ou gris à 20 % d'engraissement
    CHECK(img::forFile(img::documentFromFlat(flatSample(ColorMode::Grayscale, SampleType::U8, false), "a", "b"), tiff).icc == img::IccProfile::builtin("dot-gain-20-compat")->bytes());
    // OpenEXR et HDR : 1 reste 1, 0,5 en sRVB vaut 0,214 en lumière
    img::FlatImage mid;
    mid.allocate(2, 1, {ColorMode::Rgb, SampleType::U16});
    for (int c = 0; c < 4; ++c) {
        img::writeSample(mid.at(0), SampleType::U16, c, c < 3 ? 0.5f : 1.f);
        img::writeSample(mid.at(1), SampleType::U16, c, 1.f);
    }
    img::FileTraits exr;
    exr.linear = true;
    const img::FlatImage linear = img::forFile(img::documentFromFlat(mid, "a", "b"), exr);
    CHECK(linear.format.sample == SampleType::F32 && std::abs(img::readSample(linear.at(0), SampleType::F32, 1) - 0.2140f) < 1e-3f && std::abs(img::readSample(linear.at(1), SampleType::F32, 1) - 1.f) < 1e-4f);
    // Bichromie : les encres imprimées, en RVB
    img::Document duo = img::documentFromFlat(flatSample(ColorMode::Grayscale, SampleType::U8, false), "a", "b");
    duo.color.format.mode = ColorMode::Duotone;
    auto inks = std::make_shared<img::Duotone>();
    inks->inks.push_back({"Rouge", {1, 0, 0}});
    duo.color.duotone = inks;
    const img::FlatImage printed = img::forFile(duo, tiff);
    CHECK(printed.format.mode == ColorMode::Rgb && printed.px[0] == 255 && printed.px[1] == 0);
    // Deux calques : l'image fusionnée
    d.addLayer("dessus");
    d.layer(1).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
    float px[5];
    img::mergedNative(d, {4, 4, 1, 1}, px);
    CHECK(px[4] == 1.f && px[0] < 0.01f && px[3] < 0.01f);
}

static void testColorLookupExport()
{
    img::Document d(10, 10);
    d.addLayer("Arrière-plan");
    const int inv = d.addLayer("Négatif 1");
    d.layer(inv).adjustment = std::make_shared<const img::Adjustment>();
    d.layer(inv).mask = img::LayerMask{}; // le masque est ignoré
    const int hidden = d.addLayer("Isohélie 1");
    auto post = std::make_shared<img::Adjustment>();
    post->kind = img::Adjustment::Kind::Posterize;
    d.layer(hidden).adjustment = post;
    d.layer(hidden).visible = false;
    CHECK((img::lutLayers(d) == std::vector<int>{inv}));
    const auto table = img::bakeLut(d, 3);
    CHECK(table.size() == 27);
    CHECK((table[0] == std::array<float, 3>{1, 1, 1}));  // noir inversé
    CHECK((table[1] == std::array<float, 3>{127 / 255.0f, 1, 1})); // rouge 128 → 127, rouge le plus rapide
    CHECK((table[26] == std::array<float, 3>{0, 0, 0})); // blanc
    CHECK((table[3] == std::array<float, 3>{1, 127 / 255.0f, 1})); // puis le vert
    const std::string cube = img::cubeText(table, 3, "Essai", "Moi");
    CHECK(cube.starts_with("TITLE \"Essai\"\n"));
    CHECK(cube.find("# Copyright Moi\n") != std::string::npos);
    CHECK(cube.find("LUT_3D_SIZE 3\nDOMAIN_MIN 0.0 0.0 0.0\nDOMAIN_MAX 1.0 1.0 1.0\n1.000000 1.000000 1.000000\n0.498039 1.000000 1.000000\n") != std::string::npos);
}

static void testMeasureFeatures()
{
    // Test de PhotoCraft : un carré de 10 × 10 et une ligne diagonale de 5 pixels (cinq éléments : 4-connexe)
    const int w = 30, h = 20;
    std::vector<bool> mask(size_t(w) * h, false);
    for (int y = 2; y < 12; ++y)
        for (int x = 2; x < 12; ++x) mask[size_t(y) * w + x] = true;
    for (int i = 0; i < 5; ++i) mask[size_t(5 + i) * w + 20 + i] = true;
    std::vector<float> gray(size_t(w) * h);
    for (size_t i = 0; i < gray.size(); ++i) gray[i] = i % 2 == 0 ? 0.f : 1.f;
    const auto f = measureFeatures(mask, gray, w, h, 100, 200);
    CHECK(f.size() == 6);
    CHECK(f[0].area == 100);
    CHECK((f[0].bounds == Rect{102, 202, 10, 10}));
    CHECK(std::abs(f[0].perimeter - 40) < 1e-9); // un rectangle garde ses coins
    CHECK(std::abs(f[0].circularity() - std::numbers::pi / 4) < 1e-9);
    CHECK(f[0].grayMin == 0 && f[0].grayMax == 255);
    CHECK(std::abs(f[0].grayMean - 127.5) < 3);
    uint64_t total = 0;
    CHECK(f[0].histograms.size() == 1);
    for (uint64_t v : f[0].histograms[0]) total += v;
    CHECK(total == 100);
    CHECK(f[1].area == 1 && std::abs(f[2].perimeter - f[3].perimeter) < 1e-9);
    // Un disque : circularité proche de 1 (≈ 0,89 en numérique, comme ImageJ)
    const int n = 101;
    std::vector<bool> disc(size_t(n) * n);
    for (int i = 0; i < n * n; ++i) disc[size_t(i)] = std::hypot(i % n - 50.0, i / n - 50.0) <= 40;
    const auto d = measureFeatures(disc, std::vector<float>(size_t(n) * n, 0.5f), n, n, 0, 0);
    CHECK(d.size() == 1);
    CHECK(d[0].circularity() > 0.85);
    CHECK(std::abs(d[0].perimeter / (2 * std::numbers::pi * 40) - 1) < 0.08);
    CHECK(std::abs(d[0].grayMedian - 127.5) < 0.1);
    // Formes de PhotoCraft (perimeter, hole et median de analysis_cmds/tests.rs)
    const auto shape = [](int sw, int sh, const std::function<bool(int, int)>& in) {
        std::vector<bool> m(size_t(sw) * sh);
        for (int y = 0; y < sh; ++y)
            for (int x = 0; x < sw; ++x) m[size_t(y) * sw + x] = in(x, y);
        return measureFeatures(m, {}, sw, sh, 0, 0);
    };
    const auto box = [](int x, int y, int x0, int y0, int bw, int bh) { return x >= x0 && x < x0 + bw && y >= y0 && y < y0 + bh; };
    auto p = shape(160, 120, [&](int x, int y) { return box(x, y, 16, 16, 24, 16); });
    CHECK(std::abs(p[0].perimeter - 80) < 1e-9 && std::abs(p[0].circularity() - 0.753982) < 1e-6);
    p = shape(160, 120, [&](int x, int y) { return box(x, y, 16, 16, 24, 1); });
    CHECK(std::abs(p[0].perimeter - 50) < 1e-9);
    // Un trou n'ajoute rien au périmètre ; un îlot dans le trou a le sien
    p = shape(32, 24, [&](int x, int y) { return (box(x, y, 4, 4, 6, 6) && !box(x, y, 6, 6, 2, 2)) || box(x, y, 16, 4, 8, 4); });
    CHECK(p.size() == 2 && p[0].area == 32 && p[1].area == 32 && std::abs(p[0].perimeter - 24) < 1e-9 && std::abs(p[1].perimeter - 24) < 1e-9);
    p = shape(12, 12, [&](int x, int y) { return (box(x, y, 1, 1, 10, 10) && !box(x, y, 3, 3, 6, 6)) || box(x, y, 5, 5, 2, 2); });
    CHECK(p.size() == 2 && std::abs(p[0].perimeter - 40) < 1e-9 && std::abs(p[1].perimeter - 8) < 1e-9);
    // Deux carrés qui se touchent par un coin : deux éléments de même périmètre
    p = shape(12, 12, [&](int x, int y) { return box(x, y, 1, 1, 4, 4) || box(x, y, 5, 5, 4, 4); });
    CHECK(p.size() == 2 && p[0].perimeter > 14 && std::abs(p[0].perimeter - p[1].perimeter) < 1e-9);
    // Un escalier reste une diagonale : proche des côtés et de l'hypoténuse
    for (const int step : {1, 2}) {
        p = shape(44, 44, [&](int x, int y) { return box(x, y, 2, 2, 40, 40) && (x - 2) / step <= (y - 2) / step; });
        CHECK(std::abs(p[0].perimeter / (80 + 40 * std::numbers::sqrt2) - 1) < 0.1);
    }
    // Un nombre pair de valeurs : la plus basse des deux du milieu
    CHECK(std::abs(measureFeatures(std::vector<bool>(4, true), {0, 16 / 255.f, 240 / 255.f, 1}, 4, 1, 0, 0)[0].grayMedian - 16) < 1e-2);
    // Échelle de mesure
    MeasurementScale sc;
    CHECK(sc.isDefault() && sc.factor() == 1);
    CHECK(sc.describe() == "1 pixels = 1.0000 pixels");
    sc = {50, 2, "cm"};
    CHECK(std::abs(sc.factor() - 0.04) < 1e-12);
    CHECK(sc.describe() == "50 pixels = 2.0000 cm");
    // Sélection d'un document : deux rectangles, gris de l'image fusionnée
    Document doc(40, 30);
    doc.addLayer("Calque 1");
    Mask sel = Mask::rect(40, 30, {2, 2, 5, 4});
    sel.combine(Mask::rect(40, 30, {20, 10, 3, 3}), Mask::Op::Add);
    doc.setSelection(sel);
    const auto m = measureSelection(doc, true);
    CHECK(m && m->features.size() == 2 && m->summary.area == 29);
    CHECK(m && m->summary.grayMin == 255 && m->summary.histograms.size() == 3 && m->summary.histograms[2][255] == 29); // transparent : blanc
    // Gris de travail : #808080 se lit 105,5 ; un histogramme par couche ; la couverture 127 compte, pas 126
    Document grey(40, 30);
    grey.addLayer("Calque 1");
    grey.layer(0).pixels.fillRect({0, 0, 40, 30}, {128, 64, 32, 255});
    const auto tint = measureSelection(grey, true);
    CHECK(tint && tint->summary.histograms[0][128] == 1200 && tint->summary.histograms[1][64] == 1200 && tint->summary.histograms[2][32] == 1200);
    grey.layer(0).pixels.fillRect({0, 0, 40, 30}, {128, 128, 128, 255});
    const auto mid = measureSelection(grey, true);
    CHECK(mid && std::abs(mid->summary.grayMean - 105.476562) < 0.5);
    for (const int cover : {126, 127}) {
        grey.setSelection(Mask::fromBytes(40, 30, std::vector<uint8_t>(40 * 30, static_cast<uint8_t>(cover)).data(), 40));
        CHECK(measureSelection(grey, false).has_value() == (cover == 127));
    }
    // Échelle gardée par le fichier natif
    doc.scale = {10, 1, "mm"};
    const std::vector<uint8_t> bytes = encodeDocument(doc);
    Document back;
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.scale == doc.scale);
    // Et par l'historique
    History hist;
    hist.reset(doc, "Ouvrir");
    doc.scale = {};
    hist.push(doc, "Échelle par défaut");
    CHECK(hist.undo(doc) && doc.scale == (MeasurementScale{10, 1, "mm"}));
}

// Éléments mesurés par PhotoCraft (#16495, #16507, #16509, #16523, #16546)
static void testMeasureShapes()
{
    const auto features = [](const std::vector<std::string>& rows) {
        const int w = int(rows[0].size()), h = int(rows.size());
        std::vector<bool> mask;
        for (const std::string& r : rows)
            for (char c : r) mask.push_back(c == '#');
        return measureFeatures(mask, {}, w, h, 0, 0);
    };
    const auto rect = [](int x, int y, int x0, int y0, int w, int h) { return x >= x0 && y >= y0 && x < x0 + w && y < y0 + h; };
    const auto measure = [](int w, int h, const auto& in) {
        std::vector<bool> mask;
        for (int y = 0; y < h; ++y)
            for (int x = 0; x < w; ++x) mask.push_back(in(x, y));
        return measureFeatures(mask, {}, w, h, 0, 0);
    };
    // Un trou n'ajoute rien : l'anneau 6 × 6 percé de 2 × 2 et le rectangle 8 × 4 ont 24 px de tour
    for (const auto& f : measure(32, 24, [&](int x, int y) { return (rect(x, y, 4, 4, 6, 6) && !rect(x, y, 6, 6, 2, 2)) || rect(x, y, 16, 4, 8, 4); }))
        CHECK(f.area == 32 && std::abs(f.perimeter - 24) < 1e-9 && std::abs(f.circularity() - 0.698132) < 1e-6);
    // Une île dans le trou est un élément à part
    const auto island = measure(12, 12, [&](int x, int y) { return (rect(x, y, 1, 1, 10, 10) && !rect(x, y, 3, 3, 6, 6)) || rect(x, y, 5, 5, 2, 2); });
    CHECK(island.size() == 2 && std::abs(island[0].perimeter - 40) < 1e-9 && std::abs(island[1].perimeter - 8) < 1e-9);
    const auto holed = features({"......", ".###..", ".#.#..", ".###..", "......"}), filled = features({"......", ".###..", ".###..", ".###..", "......"});
    CHECK(holed.size() == 1 && filled.size() == 1 && std::abs(holed[0].perimeter - filled[0].perimeter) < 1e-9);
    // 24 × 16 : 80 px, circularité 0,753982 ; une barre d'un pixel : 50 px
    const auto plain = measure(160, 120, [&](int x, int y) { return rect(x, y, 16, 16, 24, 16); });
    CHECK(plain.size() == 1 && std::abs(plain[0].perimeter - 80) < 1e-9 && std::abs(plain[0].circularity() - 0.753982) < 1e-6);
    CHECK(std::abs(measure(160, 120, [&](int x, int y) { return rect(x, y, 16, 16, 24, 1); })[0].perimeter - 50) < 1e-9);
    // Triangles : les marches restent en diagonale
    for (int step : {1, 2}) {
        const auto f = measure(44, 44, [&](int x, int y) { return rect(x, y, 2, 2, 40, 40) && (x - 2) / step <= (y - 2) / step; });
        CHECK(std::abs(f[0].perimeter / (80 + 40 * std::numbers::sqrt2) - 1) < 0.1);
    }
    // Deux carrés qui se touchent par un coin : deux éléments de même périmètre
    const auto corner = features({"##..", "##..", "..##", "..##"});
    CHECK(corner.size() == 2 && corner[0].perimeter == corner[1].perimeter && corner[0].area == 4);
    // Médiane d'un nombre pair : la plus basse des deux du milieu
    const auto median = measureFeatures({true, true, true, true}, {0, 16 / 255.f, 240 / 255.f, 1}, 4, 1, 0, 0);
    CHECK(std::abs(median[0].grayMedian - 16) < 0.01);
    // Sélection : 127 compte, 126 non ; un pixel transparent vaut blanc
    Document doc(4, 1);
    doc.addLayer("vide");
    const uint8_t coverage[4] = {255, 127, 126, 0};
    doc.setSelection(Mask::fromBytes(4, 1, coverage, 4));
    const auto m = measureSelection(doc, true);
    CHECK(m && m->summary.area == 2 && std::abs(m->summary.grayMean - 255) < 0.01);
}

static void testMeasurementLog()
{
    Document doc(64, 48);
    doc.addLayer("Calque 1");
    MeasurementLog log;
    // Sans sélection, ni règle, ni comptage : rien à mesurer tout seul ; la source Sélection mesure tout le document
    CHECK(!log.record(doc, "doc", "t", {}).empty() && log.rows.empty());
    CHECK(log.record(doc, "doc", "2026-12-11T10:00:00", {}, MeasureSource::Selection).empty());
    CHECK(log.rows.size() == 1);
    CHECK(std::get<std::string>(log.rows[0].values.at(DataPoint::Label)) == "Mesure 1");
    CHECK(std::get<double>(log.rows[0].values.at(DataPoint::Area)) == 64 * 48);
    // Avec l'échelle : surfaces au carré du facteur, longueurs au facteur
    doc.scale = {2, 1, "mm"};
    Mask sel = Mask::rect(64, 48, {0, 0, 10, 4});
    sel.combine(Mask::rect(64, 48, {20, 20, 4, 4}), Mask::Op::Add);
    doc.setSelection(sel);
    CHECK(log.record(doc, "doc", "t", {}).empty());
    CHECK(log.rows.size() == 4); // résumé + deux éléments
    CHECK(std::get<std::string>(log.rows[1].values.at(DataPoint::Label)) == "Mesure 2");
    CHECK(std::get<double>(log.rows[1].values.at(DataPoint::Area)) == (40 + 16) * 0.25);
    CHECK(std::get<double>(log.rows[1].values.at(DataPoint::Count)) == 2);
    CHECK(std::get<std::string>(log.rows[2].values.at(DataPoint::Label)) == "Élément 1");
    CHECK(std::get<double>(log.rows[2].values.at(DataPoint::Width)) == 5 && !log.rows[2].values.contains(DataPoint::Count));
    CHECK(std::get<double>(log.rows[1].values.at(DataPoint::ScaleFactor)) == 2); // pixels par unité
    CHECK(std::get<std::string>(log.rows[1].values.at(DataPoint::Scale)) == "2 pixels = 1.0000 mm");
    // Règle : longueur à l'échelle et angle depuis l'horizontale, sens antihoraire
    doc.setSelection(Mask{});
    RulerLine r{{0, 0}, {30, -40}, {}};
    CHECK(log.record(doc, "doc", "t", r).empty());
    CHECK(std::get<double>(log.rows.back().values.at(DataPoint::Length)) == 25);
    CHECK(std::abs(std::get<double>(log.rows.back().values.at(DataPoint::Angle)) - 53.1301) < 1e-3);
    CHECK(!log.rows.back().values.contains(DataPoint::Area));
    // Comptage : « Comptage N », nombre de repères
    doc.countGroups.push_back({});
    doc.countGroups.back().points = {{1, 1}, {2, 2}, {3, 3}};
    CHECK(log.record(doc, "doc", "t", {}).empty());
    CHECK(std::get<std::string>(log.rows.back().values.at(DataPoint::Label)) == "Comptage 4");
    CHECK(std::get<double>(log.rows.back().values.at(DataPoint::Count)) == 3);
    // Un groupe masqué n'est pas compté ; sans aucun repère, rien à enregistrer
    doc.countGroups.push_back(doc.countGroups[0]);
    doc.countGroups.back().visible = false;
    {
        MeasurementLog counts;
        CHECK(counts.record(doc, "doc", "t", {}).empty() && std::get<double>(counts.rows[0].values.at(DataPoint::Count)) == 3);
        CHECK(!counts.record(Document(8, 8), "doc", "t", {}, MeasureSource::Count).empty());
    }
    // Aucun point de données pour la source : l'alerte, rien d'enregistré, pas d'étiquette usée
    MeasurementLog off;
    off.dataPoints.fill(false);
    CHECK(!off.record(doc, "doc", "t", {}).empty());
    CHECK(off.rows.empty() && off.nextMeasurement == 0);
    // Points de données choisis : seuls ceux-là
    MeasurementLog some;
    some.dataPoints.fill(false);
    some.dataPoints[size_t(DataPoint::Area)] = some.dataPoints[size_t(DataPoint::Perimeter)] = true;
    doc.countGroups.clear();
    CHECK(some.record(doc, "doc", "t", {}, MeasureSource::Selection).empty());
    CHECK(some.rows[0].values.size() == 2);
    CHECK((some.columns() == std::vector<DataPoint>{DataPoint::Area, DataPoint::Perimeter}));
    // CSV : titres de Photoshop, formules neutralisées
    MeasurementLog evil;
    evil.dataPoints.fill(false);
    evil.dataPoints[size_t(DataPoint::Document)] = evil.dataPoints[size_t(DataPoint::Count)] = true;
    CHECK(evil.record(doc, "=SUM(A1)", "t", {}, MeasureSource::Selection).empty());
    CHECK(evil.csv() == "Document,Nombre\n'=SUM(A1),1\n");
    MeasurementLog neg;
    neg.dataPoints.fill(false);
    neg.dataPoints[size_t(DataPoint::Document)] = true;
    CHECK(neg.record(doc, "-12.5", "t", {}, MeasureSource::Selection).empty() && neg.csv() == "Document\n-12.5\n");
    CHECK(neg.record(doc, "a,b", "t", {}, MeasureSource::Selection).empty() && neg.csv({neg.rows.back().id}) == "Document\n\"a,b\"\n");
    // Supprimer
    log.remove({log.rows[0].id});
    CHECK(log.rows.size() == 5);
    // Rapporteur : angle entre les branches
    CHECK(std::abs(rulerAngle({{0, 0}, {10, 0}, RulerPoint{0, -10}}) - 90) < 1e-9);
    // Marqueur d'échelle : longueur ronde, barre en bas à gauche
    Document wide(1000, 400);
    CHECK(niceScaleLength(wide) == 200);
    wide.scale = {100, 1, "cm"};
    CHECK(niceScaleLength(wide) == 2);
    const auto bar = scaleBarRect(wide, 2, 12, true, false);
    CHECK(bar && bar->x == 50 && bar->w == 200 && bar->h == 4 && bar->y == 400 - 20 - 4 - 27); // 5 % de marge, 4 px au moins
    CHECK(bar && scaleTextBaseline(wide, *bar, 12, false) == 400 - 20 - 3);
    CHECK(!scaleBarRect(wide, 20, 12, true, false)); // plus large que l'image
    CHECK(!scaleBarRect(Document(100, 6), 10, 12, true, false));
}

static void testMaskDensityFeather()
{
    // Document 200 × 200 blanc, calque noir, masque qui ne laisse voir que le carré 50..150 (PhotoCraft, mesures de
    // Photoshop)
    const auto make = [](float density, float feather) {
        Document d(200, 200);
        d.addLayer("fond");
        d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
        d.addLayer("noir");
        d.layer(1).pixels.fillRect(d.bounds(), {0, 0, 0, 255});
        LayerMask m(0);
        m.pixels.fillRect({50, 50, 100, 100}, {255, 255, 255, 255});
        m.density = density;
        m.feather = feather;
        d.layer(1).mask = std::move(m);
        return d;
    };
    const auto row = [](const Document& d, int y) {
        std::vector<uint8_t> px(200 * 4);
        d.composite({0, y, 200, 1}, px.data(), 200 * 4);
        std::vector<int> out(200);
        for (int x = 0; x < 200; ++x) out[static_cast<size_t>(x)] = px[static_cast<size_t>(x) * 4];
        return out;
    };
    // Contour progressif de 10 px : la rampe de Photoshop à 2 niveaux près, centrée sur le bord, symétrique
    const int ps[15] = {249, 242, 232, 216, 195, 170, 142, 113, 85, 60, 39, 23, 13, 6, 2};
    Document d = make(1, 10);
    std::vector<int> r = row(d, 100);
    int dev = 0;
    for (int i = 0; i < 15; ++i) dev = std::max(dev, std::abs(r[static_cast<size_t>(30 + 3 * i)] - ps[i]));
    CHECK(dev <= 2);
    CHECK(std::abs(r[49] + r[50] - 255) <= 2 && r[100] == 0);
    bool symmetric = true;
    for (int x = 0; x < 200; ++x) symmetric = symmetric && std::abs(r[static_cast<size_t>(x)] - r[static_cast<size_t>(199 - x)]) <= 1;
    CHECK(symmetric);
    // Composé tuile par tuile : même résultat qu'en un seul morceau (le cache du masque effectif)
    std::vector<uint8_t> whole(200 * 200 * 4), parts(200 * 200 * 4);
    d.composite(d.bounds(), whole.data(), 200 * 4);
    for (int y = 0; y < 200; y += 64)
        for (int x = 0; x < 200; x += 64) {
            const Rect t = Rect{x, y, 64, 64}.intersected(d.bounds());
            d.composite(t, parts.data() + (static_cast<size_t>(t.y) * 200 + t.x) * 4, 200 * 4);
        }
    CHECK(whole == parts);
    // Peindre le masque change le résultat (révision du tampon)
    d.layer(1).mask->pixels.fillRect({0, 0, 200, 200}, {255, 255, 255, 255});
    CHECK(compositeAt(d, 10, 100).r == 0);

    // Densité 50 % : le calque se voit à moitié hors du carré, en entier dedans
    d = make(0.5f, 0);
    r = row(d, 100);
    CHECK(r[0] >= 127 && r[0] <= 128 && r[199] >= 127 && r[199] <= 128 && r[100] == 0 && r[50] == 0);
    CHECK(row(d, 0)[100] >= 127 && row(d, 0)[100] <= 128);

    // Bord de la zone de travail : le masque continue au-delà (Photoshop) ; la moitié gauche visible garde son
    // bord blanc sur toute la hauteur
    {
        Document e(160, 80);
        e.addLayer("noir");
        e.layer(0).pixels.fillRect(e.bounds(), {0, 0, 0, 255});
        LayerMask m(0);
        m.pixels.fillRect({0, 0, 80, 80}, {255, 255, 255, 255});
        m.feather = 32;
        e.layer(0).mask = std::move(m);
        uint8_t px[4];
        e.composite({0, 0, 1, 1}, px, 4);
        CHECK(px[3] > 250);
        uint8_t top[4], mid[4];
        e.composite({70, 0, 1, 1}, top, 4);
        e.composite({70, 40, 1, 1}, mid, 4);
        CHECK(std::abs(top[3] - mid[3]) <= 1);
    }

    // Appliquer le masque garde l'aspect ; le fichier garde les deux réglages
    d = make(0.6f, 3);
    const Rgba8 before = compositeAt(d, 48, 100);
    const std::vector<uint8_t> bytes = encodeDocument(d);
    std::string error;
    Document back(1, 1);
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.layer(1).mask && std::abs(back.layer(1).mask->density - 0.6f) < 1e-6f && back.layer(1).mask->feather == 3.f);
    applyLayerMask(d.layer(1), d.bounds());
    CHECK(!d.layer(1).mask && std::abs(compositeAt(d, 48, 100).r - before.r) <= 1);
    CHECK(std::abs(featherSigma(1) * featherSigma(1) - (1 + 1.f / 6)) < 1e-4f && featherSigma(0) == 0);

    // Partie sélectionnée d'un masque transformée seule ; la place quittée prend la valeur hors des tuiles (PhotoCraft)
    {
        LayerMask m(255);
        m.pixels.fillRect({10, 10, 10, 10}, {0, 0, 0, 255});
        LayerMask all = m;
        transformMaskPart(all, Mask{}, Affine::translation(40, 50), Resample::Bicubic);
        CHECK(all.value(55, 65) < 3 && all.value(15, 15) > 252);
        transformMaskPart(m, Mask::rect(100, 100, {10, 10, 5, 10}), Affine::translation(0, 50), Resample::Bicubic);
        CHECK(m.value(12, 65) < 3 && m.value(12, 15) > 252);
        CHECK(m.value(17, 15) < 3 && m.value(17, 65) > 252); // la partie non sélectionnée reste
    }

    // Affichage du masque du calque actif : seul en gris, ou en surimpression rouge à 50 % sur les zones masquées
    {
        Document m(20, 10);
        m.addLayer("fond");
        m.layer(0).pixels.fillRect(m.bounds(), {255, 255, 255, 255});
        m.addLayer("rouge");
        m.layer(1).pixels.fillRect(m.bounds(), {255, 0, 0, 255});
        m.layer(1).mask = maskFromSelection(Mask::rect(20, 10, {10, 0, 10, 10}), true); // gauche masquée
        CHECK(viewIsPlain(m));
        m.maskView = 1;
        CHECK(!viewIsPlain(m));
        uint8_t px[4];
        compositeView(m, {2, 2, 1, 1}, px, 4);
        CHECK(px[0] == 0 && px[1] == 0 && px[3] == 255);
        compositeView(m, {15, 2, 1, 1}, px, 4);
        CHECK(px[0] == 255 && px[1] == 255);
        m.maskView = 2;
        compositeView(m, {2, 2, 1, 1}, px, 4); // blanc sous un voile rouge à 50 %
        CHECK(px[0] == 255 && std::abs(px[1] - 128) <= 1 && std::abs(px[2] - 128) <= 1);
        compositeView(m, {15, 2, 1, 1}, px, 4); // visible : le calque rouge, sans voile
        CHECK(px[0] == 255 && px[1] == 0);
        // Les options d'affichage restent dans le fichier
        m.maskOverlayColor = {0, 0, 255};
        m.maskOverlayOpacity = 70;
        const std::vector<uint8_t> mb = encodeDocument(m);
        Document mback(1, 1);
        std::string merr;
        CHECK(decodeDocument(mb.data(), mb.size(), mback, merr) && mback.maskOverlayColor[2] == 255 && mback.maskOverlayOpacity == 70);
    }

    // Masque vectoriel : la même rampe de Photoshop (mesurée sur un rectangle de forme, contour progressif de 10 px)
    {
        Document v(200, 200);
        v.addLayer("fond");
        v.layer(0).pixels.fillRect(v.bounds(), {255, 255, 255, 255});
        v.addLayer("noir");
        v.layer(1).pixels.fillRect(v.bounds(), {0, 0, 0, 255});
        VectorMask vm{rectShape(50, 50, 100, 100)};
        vm.feather = 10;
        v.layer(1).vmask = vm;
        std::vector<int> vr = row(v, 100);
        int vdev = 0;
        for (int i = 0; i < 15; ++i) vdev = std::max(vdev, std::abs(vr[static_cast<size_t>(30 + 3 * i)] - ps[i]));
        CHECK(vdev <= 2);
        CHECK(std::abs(vr[49] + vr[50] - 255) <= 2 && vr[100] == 0);
        // Densité 50 % : à moitié au-delà du tracé
        v.layer(1).vmask->feather = 0;
        v.layer(1).vmask->density = 0.5f;
        vr = row(v, 100);
        CHECK(vr[10] >= 127 && vr[10] <= 128 && vr[100] == 0);
        const std::vector<uint8_t> vb = encodeDocument(v);
        Document vback(1, 1);
        CHECK(decodeDocument(vb.data(), vb.size(), vback, error) && vback.layer(1).vmask && vback.layer(1).vmask->density == 0.5f);
    }
}

// Masques et contours de 0 à 1, sans l'arrondi à 8 bits
static void testExactMasks()
{
    LayerMask m(255);
    m.pixels.fillRect({0, 0, 4, 8}, {0, 0, 0, 255});
    m.density = .5f;
    float row[8];
    readEffectiveMaskRow(m, {0, 0, 8, 8}, 0, 3, 8, row);
    CHECK(row[7] == 1 && row[0] > 0 && row[0] < 1);
    uint8_t bytes[8];
    readEffectiveMaskRow(m, {0, 0, 8, 8}, 0, 3, 8, bytes);
    for (int i = 0; i < 8; ++i) CHECK(std::abs(bytes[i] / 255.f - row[i]) < .003f);
    VectorMask v;
    v.path = rectShape(1.3, 1, 4, 4);
    const Rect r{0, 0, 8, 8};
    const std::vector<float> fine = vectorMaskCoverageExact(v, r, r);
    const std::vector<uint8_t> coarse = vectorMaskCoverage(v, r, r);
    CHECK(near(fine[2 * 8 + 1], .7f, .01f) && fine[2 * 8 + 3] == 1 && fine[7 * 8 + 7] == 0);
    for (size_t i = 0; i < fine.size(); ++i) CHECK(std::abs(coarse[i] / 255.f - fine[i]) < .003f);
}

static void testTranslate()
{
    // Sans traducteur installé, le texte français reste ; %1, %2 sont remplacés dans l'ordre
    CHECK(img::translate("core", "Ombre portée") == "Ombre portée");
    CHECK(img::arg(img::arg("Le calque « %1 » a %2 masques (%1)", "Fond"), "2") == "Le calque « Fond » a 2 masques (Fond)");
    CHECK(img::arg("sans paramètre", "x") == "sans paramètre");
    img::setTranslator([](const char*, const char* text) { return std::string(text) == "Oui" ? std::string("Yes") : std::string(text); });
    CHECK(img::translate("core", "Oui") == "Yes");
    img::setTranslator(nullptr);
}

static std::vector<uint8_t> readFixture(const char* name)
{
    std::ifstream f(std::string(IMAGINE_TEST_FIXTURES) + "/" + name, std::ios::binary);
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), {});
}

// ---------------------------------------------------------------- PSD (core/psd)

static std::vector<uint8_t> flatPixels(const img::Document& d)
{
    std::vector<uint8_t> px(static_cast<size_t>(d.width()) * static_cast<size_t>(d.height()) * 4);
    d.composite(d.bounds(), px.data(), static_cast<std::ptrdiff_t>(d.width()) * 4);
    return px;
}

static int worstGap(const std::vector<uint8_t>& a, const std::vector<uint8_t>& b)
{
    if (a.size() != b.size()) return 999;
    int worst = 0;
    for (size_t i = 0; i < a.size(); ++i) worst = std::max(worst, std::abs(a[i] - b[i]));
    return worst;
}

static img::Document openPsd(const std::vector<uint8_t>& bytes, std::vector<std::string>* warnings = nullptr)
{
    img::Document d(1, 1);
    std::string error;
    const bool ok = img::readPsd(bytes, d, error, warnings);
    if (!ok) std::printf("  PSD refusé : %s\n", error.c_str());
    CHECK(ok);
    return d;
}

// Ce qu'un aller-retour doit garder : la pile, calque par calque, et l'image
static void sameDocument(const char* what, const img::Document& a, const img::Document& b, int tolerance)
{
    const int before = failures;
    CHECK(a.width() == b.width() && a.height() == b.height());
    CHECK(a.color.format.mode == b.color.format.mode && a.color.format.sample == b.color.format.sample);
    CHECK(std::abs(a.resolution - b.resolution) < 0.01);
    CHECK(a.layerCount() == b.layerCount());
    CHECK(a.channels.size() == b.channels.size());
    CHECK(a.guides == b.guides);
    CHECK(a.notes.size() == b.notes.size());
    CHECK(a.comps.list.size() == b.comps.list.size());
    for (int i = 0; i < std::min(a.layerCount(), b.layerCount()); ++i) {
        const img::Layer &x = a.layer(i), &y = b.layer(i);
        CHECK(x.name == y.name && x.depth == y.depth && x.group == y.group && x.visible == y.visible && x.clipped == y.clipped);
        CHECK(x.opacity == y.opacity && x.fillOpacity == y.fillOpacity && x.blend == y.blend && x.locks == y.locks && x.background == y.background);
        CHECK(!x.text == !y.text && !x.smart == !y.smart && !x.style == !y.style && !x.adjustment == !y.adjustment && !x.fill == !y.fill);
        CHECK(!x.mask == !y.mask && !x.vmask == !y.vmask && !x.shape == !y.shape && x.artboard == y.artboard);
        if (x.adjustment && y.adjustment) CHECK(x.adjustment->kind == y.adjustment->kind);
        if (x.text && y.text) CHECK(x.text->text == y.text->text && x.text->family == y.text->family && x.text->warpStyle == y.text->warpStyle);
        if (x.smart && y.smart) CHECK(x.smart->contents && y.smart->contents && x.smart->contents->width() == y.smart->contents->width() && x.smart->steps.size() == y.smart->steps.size());
    }
    const int gap = worstGap(flatPixels(a), flatPixels(b));
    CHECK(gap <= tolerance);
    if (failures != before) std::printf("  (%s, écart %d)\n", what, gap);
}

// Sans ce que le document garde de son fichier : tout est réécrit d'après le modèle d'Imagine
static img::Document withoutPsd(const img::Document& d)
{
    img::Document one = d;
    one.psd.reset();
    std::vector<img::Layer> layers = one.layers();
    for (img::Layer& l : layers) l.psd.reset();
    one.restore(std::move(layers), one.active());
    return one;
}

static std::vector<uint8_t> savePsd(const img::Document& d, const img::PsdWriteOptions& o = {}, std::vector<std::string>* warnings = nullptr)
{
    std::string error;
    auto bytes = img::writePsd(d, error, warnings, o);
    if (bytes.empty()) std::printf("  PSD non écrit : %s\n", error.c_str());
    CHECK(!bytes.empty());
    return bytes;
}

// tests/fixtures/psd : fichiers écrits par PhotoCraft (photocraft-io), relus puis réécrits
static void testPsdFixtures()
{
    using namespace img;
    const auto open = [](const char* name) { return openPsd(readFixture((std::string("psd/") + name).c_str())); };
    const Document bitmap = open("bitmap.psd"), indexed = open("indexe.psd"), duotone = open("bichromie.psd"), inks = open("multicouche.psd");
    CHECK(bitmap.color.format.mode == ColorMode::Bitmap && bitmap.width() == 21 && bitmap.height() == 13);
    CHECK(indexed.color.format.mode == ColorMode::Indexed && indexed.color.table && !indexed.color.table->colors.empty());
    CHECK(duotone.color.format.mode == ColorMode::Duotone && duotone.color.duotone && !duotone.color.duotone->inks.empty());
    // Multicouche : l'image est dans ses encres
    CHECK(inks.color.format.mode == ColorMode::Multichannel && inks.channels.size() == 2 && inks.channels[0].spot && inks.channels[0].visible);
    CHECK(inks.channels[0].name == "Encre 0" && std::abs(inks.channels[0].color[1] - 0.7f) < 0.001f && inks.channels[0].opacity == 0);
    const Document psb = open("gen_rgb8.psb");
    CHECK(psb.layerCount() > 40 && psb.resolution == 300 && psb.guides.size() == 2 && psb.channels.size() == 1);
    CHECK(psb.layer(1).name == "Negative 😀" && psb.layer(1).opacity == 200 && psb.layer(1).fillOpacity == 128 && psb.layer(1).blend == BlendMode::Multiply);
    const Document text = open("texte_deforme.psd"), smart = open("objet_style.psd"), extras = open("ressources.psd");
    CHECK(text.layer(1).text && text.layer(1).text->warped() && !text.layer(1).text->text.empty());
    CHECK(smart.layer(1).smart && smart.layer(1).smart->contents && smart.layer(1).smart->contents->layerCount() > 0);
    CHECK(extras.channels.size() == 3 && extras.comps.list.size() == 2 && extras.guides.size() == 3 && extras.notes.size() == 1 && extras.resolution == 150);

    for (const char* name : {"bitmap.psd", "indexe.psd", "bichromie.psd", "multicouche.psd", "gen_rgb8.psb", "texte_deforme.psd", "objet_style.psd", "ressources.psd", "effet_superpositions.psd"}) {
        const Document d = open(name);
        PsdWriteOptions o;
        o.big = std::string(name).ends_with(".psb");
        const auto kept = savePsd(d, o);
        CHECK(isPsd(kept) && kept[5] == (o.big ? 2 : 1));
        sameDocument(name, d, openPsd(kept), 0);
        // L'autre version du format, d'après le seul modèle
        o.big = !o.big;
        sameDocument(name, d, openPsd(savePsd(withoutPsd(d), o)), 1);
    }
}

static void testPsdModes()
{
    using namespace img;
    // Un document fait ici, dans chaque mode et chaque profondeur que le format a
    for (const ColorMode mode : {ColorMode::Grayscale, ColorMode::Rgb, ColorMode::Cmyk, ColorMode::Lab})
        for (const SampleType sample : {SampleType::U8, SampleType::U16, SampleType::F32}) {
            if (sample == SampleType::F32 && mode != ColorMode::Rgb && mode != ColorMode::Grayscale) continue;
            Document d(70, 50);
            d.addLayer("Fond");
            d.layer(0).pixels.fillRect(d.bounds(), {200, 180, 40, 255});
            d.layer(0).background = true;
            d.addLayer("Tache");
            d.layer(1).pixels.fillRect({10, 5, 30, 20}, {20, 60, 100, 128});
            d.layer(1).opacity = 180;
            convertDepth(d, sample, false, "Fond", "Fusion");
            convertMode(d, mode, false, "Fond");
            AlphaChannel c;
            c.name = "Sélection é";
            c.plane.pixels.fillRect({3, 4, 20, 10}, {255, 255, 255, 255});
            c.color = {0, 1, 0};
            c.selectedAreas = true;
            AlphaChannel ink = c;
            ink.name = "Or";
            ink.spot = true;
            ink.opacity = 0.6f;
            d.channels = {c, ink};
            const Document back = openPsd(savePsd(d));
            sameDocument("mode fait ici", d, back, 2);
            CHECK(back.channels.size() == 2 && back.channels[0].name == c.name && back.channels[0].selectedAreas && !back.channels[0].spot);
            CHECK(back.channels[1].spot && std::abs(back.channels[1].opacity - 0.6f) < 0.01f && back.channels[1].plane.value(5, 6) == 255 && back.channels[1].plane.value(0, 0) == 0);
        }
    // Multicouche : ses encres, dans leur ordre ; jamais en 32 bits
    Document d(20, 10);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect(d.bounds(), {200, 180, 40, 255});
    d.layer(0).background = true;
    convertToMultichannel(d, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Arrière-plan");
    const Document back = openPsd(savePsd(d));
    CHECK(back.color.format.mode == ColorMode::Multichannel && back.channels.size() == 3);
    CHECK(back.channels.size() == 3 && back.channels[1].name == "Magenta" && back.channels[1].spot && back.channels[1].plane.value(4, 4) == d.channels[1].plane.value(4, 4));
    CHECK(worstGap(flatPixels(d), flatPixels(back)) <= 1);
    // Un document ouvert puis converti dans un autre mode s'enregistre dans ce mode, sans rien reprendre de faux
    Document rgb = openPsd(readFixture("psd/ressources.psd"));
    convertMode(rgb, ColorMode::Cmyk, false, "Arrière-plan");
    sameDocument("converti", rgb, openPsd(savePsd(rgb)), 2);
    convertDepth(rgb, SampleType::U16, false, "Arrière-plan", "Fusion");
    sameDocument("converti en 16 bits", rgb, openPsd(savePsd(rgb)), 2);
}

static void testPsdLayers()
{
    using namespace img;
    Document d(64, 48);
    d.resolution = 150;
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect(d.bounds(), {240, 240, 240, 255});
    d.layer(0).background = true;
    // Masque de fusion avec densité et contour progressif
    d.addLayer("Masqué");
    d.layer(1).pixels.fillRect({-5, -5, 40, 30}, {250, 10, 10, 255}); // dépasse du canevas
    d.layer(1).mask.emplace(uint8_t{0});
    d.layer(1).mask->pixels.fillRect({4, 4, 20, 12}, {255, 255, 255, 255});
    d.layer(1).mask->density = 0.5f;
    d.layer(1).mask->feather = 2.5f;
    d.layer(1).mask->linked = false;
    // Calque de réglage écrêté, style
    d.addLayer("Réglage");
    d.layer(2).adjustment = std::make_shared<const Adjustment>(Adjustment{.kind = Adjustment::Kind::Invert});
    d.layer(2).clipped = true;
    d.addLayer("Dégradé");
    FillContent g;
    g.kind = FillContent::Kind::Gradient;
    g.stops = {{0.f, {1, 0, 0}}, {1.f, {0, 0, 1}}};
    g.offsetX = 0.25f;
    d.layer(3).fill = std::make_shared<const FillContent>(g);
    d.layer(3).opacity = 100;
    Homography place;
    place.m = {0.5, 0, 12, 0, 0.5, 8, 0, 0, 1};
    Document inside(40, 30);
    inside.addLayer("Contenu");
    inside.layer(0).pixels.fillRect({5, 5, 25, 20}, {0, 120, 255, 255});
    std::vector<Layer> layers = d.layers();
    layers.push_back(smartLayerFromDocument(inside, "Objet", "objet.png", place));
    d.restore(std::move(layers), 4);
    std::vector<std::string> warnings;
    const Document back = openPsd(savePsd(d, {}, &warnings));
    CHECK(warnings.empty());
    sameDocument("calques", d, back, 2);
    CHECK(back.layer(1).mask && std::abs(back.layer(1).mask->density - 0.5f) < 0.01f && std::abs(back.layer(1).mask->feather - 2.5f) < 0.01f && !back.layer(1).mask->linked);
    CHECK(back.layer(1).bounds().x < 0); // les pixels hors du canevas restent
    CHECK(back.layer(3).fill && std::abs(back.layer(3).fill->offsetX - 0.25f) < 0.001f);
    const SmartObject& sm = *back.layer(4).smart;
    CHECK(sm.contents->width() == 40 && sm.contents->height() == 30 && sm.contents->layer(0).name == "Contenu");
    // Deux exemplaires d'un même contenu le partagent après l'aller-retour
    const int copy = d.duplicateLayer(4);
    const Document twice = openPsd(savePsd(d));
    CHECK(copy >= 0 && twice.layer(4).smart && twice.layer(5).smart && twice.layer(4).smart->contentsId == twice.layer(5).smart->contentsId);
    // Sans compatibilité maximale, l'image fusionnée est blanche et les calques restent
    PsdWriteOptions small;
    small.maximizeCompatibility = false;
    sameDocument("image blanche", d, openPsd(savePsd(d, small)), 2);
    // Ce que les options laissent de côté
    small = {};
    small.alphaChannels = false;
    AlphaChannel c;
    c.name = "A";
    d.channels = {c};
    CHECK(openPsd(savePsd(d, small)).channels.empty() && openPsd(savePsd(d)).channels.size() == 1);
}

// Ce qu'Imagine ne comprend pas reste dans le fichier : bloc de calque, ressource et bloc global inconnus
static void testPsdUnknownBlocks()
{
    using namespace img;
    const auto has = [](const std::vector<uint8_t>& b, std::string_view s) { return std::search(b.begin(), b.end(), s.begin(), s.end()) != b.end(); };
    const auto source = readFixture("psd/ressources.psd"); // les blocs lus pointent dedans
    psd::File f = psd::parseFile(source);
    const auto payload = [](std::string_view s) { return std::make_shared<const psd::Bytes>(s.begin(), s.end()); };
    f.layers[1].blocks.push_back({"8BIM", "zzzz", payload("bloc de calque!!")});
    f.blocks.push_back({"8BIM", "yyyy", payload("bloc du document")});
    f.resources.push_back({4999, {}, payload("ressource inconnue")});
    const auto bytes = psd::writeFile(f);
    Document d = openPsd(bytes);
    d.layer(1).name = "Renommé"; // un changement ailleurs ne les fait pas perdre
    d.layer(1).opacity = 90;
    const auto out = savePsd(d);
    CHECK(has(out, "bloc de calque!!") && has(out, "bloc du document") && has(out, "ressource inconnue"));
    const Document back = openPsd(out);
    CHECK(back.layer(1).name == "Renommé" && back.layer(1).opacity == 90);
}

// Fichiers tronqués ou altérés : refusés ou lus, sans plantage ni allocation sans borne
static void testPsdDamaged()
{
    using namespace img;
    std::string error;
    Document d(1, 1);
    CHECK(!isPsd({}) && !readPsd({}, d, error) && !error.empty());
    uint32_t seed = 12345;
    const auto next = [&seed] { return seed = seed * 1664525u + 1013904223u; };
    for (const char* name : {"psd/multicouche.psd", "psd/indexe.psd", "psd/ressources.psd", "psd/texte_deforme.psd", "psd/objet_style.psd"}) {
        const auto whole = readFixture(name);
        for (int k = 0; k < 24; ++k) {
            auto cut = whole;
            cut.resize(whole.size() * static_cast<size_t>(k) / 24);
            Document one(1, 1);
            readPsd(cut, one, error);
            auto bent = whole;
            for (int n = 0; n < 6; ++n) bent[next() % bent.size()] = static_cast<uint8_t>(next() >> 24);
            Document two(1, 1);
            if (readPsd(bent, two, error)) CHECK(two.width() > 0 && two.layerCount() > 0);
        }
    }
    // Un en-tête qui annonce une image immense : refusé avant toute allocation
    auto huge = readFixture("psd/gen_rgb8.psb");
    for (const size_t at : {14u, 18u}) huge[at] = 0, huge[at + 1] = 4, huge[at + 2] = 0x93, huge[at + 3] = 0xe0; // 300 000 pixels
    CHECK(!readPsd(huge, d, error));
    PsdReadOptions tight;
    tight.pixelBudget = 1000;
    CHECK(!readPsd(readFixture("psd/ressources.psd"), d, error, nullptr, tight));
}

static void testPsdEngineAndDescriptors()
{
    using namespace img::psd;
    const std::string text("\n\n<<\n\t/Nom\n\t<<\n\t\t/Taille 12.5\n\t\t/Actif true\n\t\t/Liste [ 1 2 3 ]\n\t>>\n>>");
    const EngineValue v = parseEngine({reinterpret_cast<const uint8_t*>(text.data()), text.size()});
    CHECK(v.path({"Nom", "Taille"}) && v.path({"Nom", "Taille"})->number() == 12.5 && v.path({"Nom", "Actif"})->flag() == true);
    CHECK(v.path({"Nom", "Liste"})->list()->size() == 3);
    EngineValue made = EngineValue::dict();
    made.set("Texte", EngineValue::string("é (parenthèse) \\ 😀\r"));
    made.set("Rang", EngineValue::of(7));
    CHECK(parseEngine(writeEngine(made)) == made);
    Descriptor d("Tst ");
    d.with("Nm  ", Value::str("Été")).with("Rds ", Value::unit("#Pxl", 2.5)).with("liste", Value::listOf({Value::integer(4), Value::boolean(true)})).with("Md  ", Value::enumeration("BlnM", "Mltp"));
    Writer w;
    writeDescriptor(w, d);
    Reader r(w.out);
    const Descriptor back = readDescriptor(r);
    CHECK(back.classId == "Tst " && back.text("Nm  ") == "Été" && back.number("Rds ") == 2.5 && back.enumValue("Md  ") == "Mltp" && back.list("liste")->size() == 2);
    Writer again;
    writeDescriptor(again, back);
    CHECK(again.out == w.out);
}

static void testPsdSmartFilters()
{
    using namespace img;
    SmartFilter f;
    f.command = "filter.blur.gaussianBlur";
    f.values = {"b:1", "s:3.5"};
    f.opacity = 128;
    f.blend = BlendMode::Multiply;
    const auto item = psd::filterToItem(f);
    CHECK(item.has_value());
    if (!item) return;
    const SmartFilter back = psd::filterFromItem(*item);
    CHECK(back.command == f.command && back.opacity == 128 && back.blend == BlendMode::Multiply && back.visible);
    const auto again = psd::filterToItem(back);
    CHECK(again && psd::filterFromItem(*again).values == back.values);
    // Un filtre inconnu garde son élément entier
    psd::Descriptor unknown("filterFX");
    unknown.with("Nm  ", psd::Value::str("Filtre d'ailleurs...")).with("filterID", psd::Value::integer(123456)).with("enab", psd::Value::boolean(true));
    const SmartFilter kept = psd::filterFromItem(unknown);
    CHECK(kept.name == "Filtre d'ailleurs" && !kept.values.empty() && psd::filterToItem(kept).has_value());
}

static void testBeautyRetouch()
{
    using namespace img::plugin;
    Error e;
    CHECK(!Manifest::parse(R"({"kind":"filter","name":"X","id":"x","imagineLayerCopy":"true"})", &e));
    const auto bytes = readFixture("../../examples/plugins/beauty-retouch-c/beauty-retouch.wasm");
    const auto plugin = Plugin::load(bytes, Limits{}, &e);
    CHECK(plugin && plugin->manifest().layerCopy);
    if (!plugin) return;
    // Mémoire déclarée par le module : plus de bandes en parallèle dans le même budget
    CHECK(plugin->memoryBytes() == 64u << 20);
    Limits tight;
    tight.maxMemoryBytes = 32u << 20;
    const auto limited = Plugin::load(bytes, tight, &e);
    CHECK(limited && limited->memoryBytes() == tight.maxMemoryBytes);
    const auto undeclared = Plugin::load(readFixture("invert.wasm"), Limits{}, &e);
    CHECK(undeclared && undeclared->memoryBytes() == Limits{}.maxMemoryBytes);

    constexpr int w = 277, h = 63;
    img::FloatImage face(w * h * 4);
    for (int y = 0; y < h; ++y) {
        for (int x = 0; x < w; ++x) {
            float* p = &face[(y * w + x) * 4];
            // Trois carnations, grain fin alterné et petite rougeur à cheval sur deux bandes.
            const float light = y < 21 ? 0.35f : y < 42 ? 0.65f : 1.f;
            const float grain = (x + y) % 2 ? 0.018f : -0.018f;
            p[0] = 0.79f * light + grain;
            p[1] = 0.55f * light + grain;
            p[2] = 0.43f * light + grain;
            p[3] = y == 0 ? 0 : y == 1 ? 0.4f : 1.f;
            if (x >= 254 && x <= 258) p[0] += 0.08f;
            if (x < 15) std::swap(p[0], p[2]);
        }
    }
    const auto render = [&](const char* json) {
        img::FloatImage out = face;
        CHECK(plugin->apply(out, w, h, 0, 0, w, h, *img::json::parse(json), &e));
        return out;
    };
    const auto off = R"({"lissage_fin":0,"lissage_moyen":0,"lissage_large":0,"corriger_les_rougeurs":0})";
    CHECK(render(off) == face);
    const auto red = render(R"({"lissage_fin":0,"lissage_moyen":0,"lissage_large":0,"corriger_les_rougeurs":100})");
    const auto smooth = render(R"({"lissage_fin":100,"lissage_moyen":100,"lissage_large":100,"corriger_les_rougeurs":0})");
    const auto textured = render(R"({"lissage_fin":0,"lissage_moyen":100,"lissage_large":100,"corriger_les_rougeurs":0})");
    const auto unmasked = render(R"({"cibler_la_peau":false,"lissage_fin":100})");
    const auto mask = render(R"({"affichage":"Masque de peau"})");
    const auto narrow = render(R"({"affichage":"Masque de peau","teinte_de_peau":50,"plage_de_teintes":0})");
    const auto hard = render(R"({"affichage":"Masque de peau","adoucissement_du_masque":0})");
    for (int y : {10, 31, 52}) {
        const int spot = 4 * (y*w + 256), cheek = 4 * (y*w + 100), blue = 4 * (y*w + 6);
        CHECK(red[spot] < face[spot] - 0.015f);
        CHECK(std::abs((red[spot] - face[spot]) + 2*(red[spot+1] - face[spot+1]) + (red[spot+2] - face[spot+2])) < 1e-5f);
        CHECK(std::abs(textured[cheek] - textured[cheek+4]) > std::abs(smooth[cheek] - smooth[cheek+4]) + 0.01f);
        CHECK(smooth[blue] == face[blue] && std::abs(unmasked[blue] - face[blue]) > 0.001f);
        CHECK(mask[cheek] > 0.95f && mask[cheek] == mask[cheek+2] && mask[blue] == 0 && narrow[cheek] < 0.05f);
        // Bord du masque (x = 15) : net sans adoucissement, progressif avec
        const int edge = 4 * (y*w + 15);
        CHECK(hard[edge-4] == 0 && hard[edge] > 0.9f && mask[edge-4] > 0.2f && mask[edge] < 0.8f);
    }
    bool sameAlpha = true;
    for (size_t i = 3; i < face.size(); i += 4) sameAlpha &= smooth[i] == face[i] && mask[i] == face[i];
    CHECK(sameAlpha);
    CHECK(std::equal(smooth.begin(), smooth.begin() + 4*w, face.begin()));

    // Les deux découpages doivent rendre exactement les mêmes pixels, jusque dans les marges.
    Limits smaller;
    smaller.bandSize = 48;
    const auto tiled = Plugin::load(bytes, smaller, &e);
    const char* widest = R"({"rayon":10,"adoucissement_du_masque":12,"corriger_les_brillances":100,"seuil":100})";
    auto actual = face;
    CHECK(tiled && tiled->apply(actual, w, h, 0, 0, w, h, *img::json::parse(widest), &e));
    CHECK(actual == render(widest));

    // Contour, plaque large et reflet sur une peau unie.
    constexpr int n = 160;
    const auto scene = [&](auto tint) {
        img::FloatImage out(n * n * 4);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x) {
                const std::array<float, 3> c = tint(x, y);
                std::copy(c.begin(), c.end(), &out[(y * n + x) * 4]);
                out[(y * n + x) * 4 + 3] = 1;
            }
        return out;
    };
    const auto apply = [&](img::FloatImage in, const char* json) {
        CHECK(plugin->apply(in, n, n, 0, 0, n, n, *img::json::parse(json), &e));
        return in;
    };
    const auto at = [&](const img::FloatImage& im, int x, int y) { return &im[(y * n + x) * 4]; };
    const std::array<float, 3> tone{0.75f, 0.56f, 0.45f};

    // Une ombre franche reste franche ; un seuil plus haut l'entame davantage.
    const auto step = scene([&](int x, int) { const float k = x < 80 ? 1.f : 0.7f; return std::array{tone[0]*k, tone[1]*k, tone[2]*k}; });
    const auto contrast = [&](const img::FloatImage& im) { return at(im, 79, 80)[1] - at(im, 80, 80)[1]; };
    const char* strict = R"({"lissage_fin":100,"lissage_moyen":100,"lissage_large":100,"seuil":0})";
    const char* loose = R"({"lissage_fin":100,"lissage_moyen":100,"lissage_large":100,"seuil":100})";
    CHECK(contrast(apply(step, strict)) > 0.95f * contrast(step));
    CHECK(contrast(apply(step, loose)) < contrast(apply(step, strict)) - 0.01f);

    // Une plaque sombre de 17 pixels résiste au lissage fin et cède au lissage large.
    const auto blotch = scene([&](int x, int y) {
        const float k = std::abs(x - 80) <= 8 && std::abs(y - 80) <= 8 ? 0.95f : 1.f;
        return std::array{tone[0]*k, tone[1]*k, tone[2]*k};
    });
    const auto gap = [&](const img::FloatImage& im) { return at(im, 120, 80)[1] - at(im, 80, 80)[1]; };
    CHECK(gap(apply(blotch, R"({"lissage_fin":100,"lissage_moyen":0,"lissage_large":0})")) > 0.95f * gap(blotch));
    CHECK(gap(apply(blotch, R"({"lissage_fin":0,"lissage_moyen":0,"lissage_large":100})")) < 0.6f * gap(blotch));

    // Le reflet s'assombrit et reprend la teinte de la peau ; autour de lui rien ne change.
    const auto glossy = scene([&](int x, int y) {
        const float s = (x - 80) * (x - 80) + (y - 80) * (y - 80) <= 25 ? 0.8f : 0.f;
        return std::array{tone[0] + s*(1 - tone[0]), tone[1] + s*(1 - tone[1]), tone[2] + s*(1 - tone[2])};
    });
    const auto matte = apply(glossy, R"({"lissage_fin":0,"lissage_moyen":0,"lissage_large":0,"corriger_les_rougeurs":0,"corriger_les_brillances":100})");
    CHECK(at(matte, 80, 80)[1] < at(glossy, 80, 80)[1] - 0.15f);
    CHECK(at(matte, 80, 80)[1] >= tone[1]);
    CHECK(at(matte, 80, 80)[0] - at(matte, 80, 80)[2] > 0.2f);
    CHECK(std::abs(at(matte, 100, 80)[1] - tone[1]) < 0.002f);
}

// Modules externes WebAssembly (ABI v1 de PhotoCraft) : JSON, manifeste, l'exemple Invert de PhotoCraft, et les
// modules hostiles (boucles sans fin, bombes de mémoire, accès hors limites, mauvais manifestes…), qui doivent
// tous échouer par une erreur, vite
static void testPlugins()
{
    using namespace img::plugin;
    // JSON : ordre des clés gardé, clé en double refusée, échappements
    {
        auto v = img::json::parse(R"({"b":1,"a":[true,null,"xé\n"],"c":-2.5e1})");
        CHECK(v && v->isObject() && v->members().size() == 3 && v->members()[0].first == "b");
        CHECK(v->find("a")->items()[2].toString() == "x\xC3\xA9\n");
        CHECK(v->find("c")->toNumber() == -25);
        CHECK(v->dump() == R"({"b":1,"a":[true,null,"xé\n"],"c":-25})");
        CHECK(!img::json::parse(R"({"a":1,"a":2})"));
        CHECK(!img::json::parse("[1,]"));
        CHECK(!img::json::parse("{} x"));
    }
    // Manifeste : paramètres dans l'ordre, valeurs vérifiées
    {
        Error e;
        auto m = Manifest::parse(R"({"id":"org.example.tone","name":"  Tone…  ","kind":"filter","overlap":4,"area":"canvas",
            "params":{"amount":{"type":"number","min":0,"max":100,"default":50},
                      "shift":{"type":"number","min":0,"max":40,"default":4,"unit":"px"},
                      "steps":{"type":"int","min":1,"max":16,"default":4},
                      "mono":{"type":"bool","default":false},
                      "mode":{"type":"choice","options":["soft","hard"],"default":"soft"},
                      "odd":{"type":"int","unit":42}}})", &e);
        CHECK(m && m->name == "Tone…" && m->overlap == 4 && m->canvasArea && m->params.size() == 6);
        CHECK(m->params[0].name == "amount" && m->params[1].pixels && !m->params[5].pixels);
        auto r = m->resolve(*img::json::parse(R"({"amount":150,"steps":3.6,"mode":"hard"})"), &e);
        CHECK(r && r->find("amount")->toNumber() == 100 && r->find("steps")->toNumber() == 4 && r->find("mode")->toString() == "hard");
        CHECK(r->find("shift")->toNumber() == 4 && r->find("mono")->toBool() == false);
        CHECK(!m->resolve(*img::json::parse(R"({"mono":1})"), &e) && e.kind == Error::Kind::Params);
        CHECK(!m->resolve(*img::json::parse(R"({"mode":"medium"})"), &e) && e.kind == Error::Kind::Params);
        const char* bad[] = {R"({"id":"a b","name":"x","kind":"filter"})", R"({"id":"a","name":"x","kind":"panel"})",
                             R"({"id":"a","name":"​","kind":"filter"})", R"({"id":"a","name":"x","kind":"filter","overlap":300})",
                             R"({"id":"a","name":"x","kind":"filter","params":{"_x":{"type":"bool"}}})",
                             R"({"id":"a","name":"x","kind":"filter","params":{"id":{"type":"bool"}}})",
                             R"({"id":"a","name":"x","kind":"filter","params":{"n":{"type":"number","min":2,"max":1,"default":1}}})",
                             R"({"id":"a","name":"x","kind":"filter","params":{"c":{"type":"choice","options":["a|b"]}}})",
                             R"({"id":"a","name":"x","kind":"filter","params":{"c":{"type":"choice","options":["a"],"default":"b"}}})",
                             R"({"id":"a","name":"x","kind":"filter","params":{"p":{"type":"bool"},"p":{"type":"int"}}})", "not json"};
        for (const char* text : bad) CHECK(!Manifest::parse(text, &e) && e.kind == Error::Kind::Manifest);
    }

    // L'exemple Invert de PhotoCraft (même fichier .wasm), sur plusieurs bandes
    const std::vector<uint8_t> invertBytes = readFixture("invert.wasm");
    Error e;
    auto invert = Plugin::load(invertBytes, Limits{}, &e);
    CHECK(invert);
    if (!invert) {
        std::printf("    %s\n", e.text().c_str());
        return;
    }
    CHECK(invert->id() == "org.photocraft.example.invert" && invert->manifest().name == "Invert (WebAssembly)" && invert->size() < 4096);
    const int w = 600, h = 300;
    img::FloatImage px(static_cast<size_t>(w) * h * 4);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &px[(static_cast<size_t>(y) * w + x) * 4];
            p[0] = ((x * 7 + y * 13) % 31) / 30.0f;
            p[1] = 1 - p[0];
            p[2] = (x % 5) / 4.0f;
            p[3] = (x + y) % 9 == 0 ? 0.0f : 0.25f + 0.75f * ((x % 4) / 3.0f);
        }
    // Les couches mêmes du document (PhotoCraft) : encres, gris, Lab, 16 et 32 bits ; un masque n'en a qu'une
    {
        const img::json::Value none;
        for (const PixelFormat f : {PixelFormat{ColorMode::Cmyk, SampleType::U16}, PixelFormat{ColorMode::Grayscale, SampleType::U8},
                                    PixelFormat{ColorMode::Lab, SampleType::F32}, PixelFormat{ColorMode::Rgb, SampleType::F32}}) {
            const auto n = static_cast<size_t>(f.channels());
            std::vector<float> in(static_cast<size_t>(300 * 20) * n, .1234f);
            for (size_t i = n - 1; i < in.size(); i += n) in[i] = .5f; // l'alpha reste
            in[0] = 2.5f; // au-dessus du blanc : gardé en 32 bits
            CHECK(invert->apply(in, 300, 20, 0, 0, 300, 20, none, &e, nullptr, nullptr, 4, f));
            bool right = in[0] == (f.sample == SampleType::F32 ? -1.5f : 0.f);
            for (size_t i = n; i < in.size(); ++i) right = right && near(in[i], i % n == n - 1 ? .5f : .8766f);
            CHECK(right);
        }
        std::vector<float> one(300 * 20, .1234f);
        CHECK(invert->apply(one, 300, 20, 0, 0, 300, 20, none, &e, nullptr, nullptr, 4, {ColorMode::Grayscale, SampleType::U16, true}));
        CHECK(near(one.front(), .8766f) && near(one.back(), .8766f));
    }
    img::FloatImage out = px;
    CHECK(invert->apply(out, w, h, 0, 0, w, h, img::json::Value(), &e));
    bool same = true;
    for (size_t i = 0; i < px.size(); i += 4) {
        const bool opaque = px[i + 3] > 0;
        for (int c = 0; c < 3; ++c) same = same && std::abs(out[i + c] - (opaque ? 1 - px[i + c] : px[i + c])) < 1e-6f;
        same = same && out[i + 3] == px[i + 3];
    }
    CHECK(same);

    // L'exemple Postérisation d'Imagine (en C) : quatre réglages, lus dans le JSON des paramètres
    {
        auto poster = Plugin::load(readFixture("posterize.wasm"), Limits{}, &e);
        CHECK(poster && poster->manifest().params.size() == 4 && poster->manifest().params[3].options.size() == 4);
        if (!poster) std::printf("    %s\n", e.text().c_str());
        img::FloatImage v = {0.3f, 0.6f, 0.9f, 1.0f};
        CHECK(poster && poster->apply(v, 1, 1, 0, 0, 1, 1, *img::json::parse(R"({"niveaux":2})"), &e));
        CHECK(v[0] == 0 && v[1] == 1 && v[2] == 1 && v[3] == 1);
        v = {0.3f, 0.6f, 0.9f, 1.0f};
        CHECK(poster && poster->apply(v, 1, 1, 0, 0, 1, 1, *img::json::parse(R"({"niveaux":2,"couches":"rouge"})"), &e));
        CHECK(v[0] == 0 && v[1] == 0.6f && v[2] == 0.9f);
    }

    // Registre : installer, lister, retirer
    registry::install(invert);
    CHECK(registry::get("org.photocraft.example.invert") == invert && registry::list().size() == 1);
    const uint64_t rev = registry::revision();
    CHECK(registry::remove("org.photocraft.example.invert") && registry::revision() != rev && !registry::get("org.photocraft.example.invert"));

    // Paramètres et géométrie de la bande : le module reçoit le JSON (longueur vérifiée)
    {
        auto p = Plugin::load(wasmtest::withFilter(wasmtest::fillWithParamsLength(), 1), Limits{}, &e);
        CHECK(p);
        img::FloatImage one(4 * 4 * 4, 1.0f);
        CHECK(p && p->apply(one, 4, 4, 10, 20, 100, 50, img::json::Value(), &e));
        const std::string expected = R"({"_image":{"x":10,"y":20,"width":4,"height":4,"overlap":0,"canvasWidth":100,"canvasHeight":50,"mode":"rgb","depth":8,"alpha":true,"channels":4}})";
        CHECK(std::abs(one[5] - expected.size() / 10000.0f) < 1e-6f);
        // Zone « content » : un calque vide n'est pas touché ; « canvas » : tout est rempli
        img::FloatImage empty(4 * 4 * 4, 0.0f);
        CHECK(p->apply(empty, 4, 4, 0, 0, 4, 4, img::json::Value(), &e) && empty[0] == 0);
        wasmtest::Options o;
        o.manifest = R"({"id":"test.gen","name":"Gen","kind":"filter","area":"canvas"})";
        o.filter = wasmtest::fillWithParamsLength();
        o.filterLocals = 1;
        auto gen = Plugin::load(wasmtest::module(o), Limits{}, &e);
        CHECK(gen && gen->apply(empty, 4, 4, 0, 0, 4, 4, img::json::Value(), &e) && empty[0] > 0);
    }
    // Sorties non finies : l'ancienne valeur ; hors de 0..1 : ramenées
    {
        auto p = Plugin::load(wasmtest::withFilter({0x20, 0x00, 0x43, 0x00, 0x00, 0xC0, 0x7F, 0x38, 0x02, 0x00, 0x20, 0x00, 0x43, 0x00, 0x00,
                                                    0xA0, 0x40, 0x38, 0x02, 0x04, 0x41, 0x00, 0x0B}),
                              Limits{}, &e);
        img::FloatImage v(4, 0.5f);
        CHECK(p && p->apply(v, 1, 1, 0, 0, 1, 1, img::json::Value(), &e) && v[0] == 0.5f && v[1] == 1.0f);
    }

    // Modules hostiles : une erreur, vite, et l'image intacte
    Limits tight;
    tight.fuelBase = 2'000'000;
    tight.fuelPerSample = 100;
    tight.maxMemoryBytes = 16u << 20;
    struct Case {
        const char* what;
        wasmtest::Bytes bytes;
        Error::Kind kind;
    };
    const auto mod = [](auto fn) {
        wasmtest::Options o;
        fn(o);
        return wasmtest::module(o);
    };
    const char* manifest = R"({"id":"test.plugin","name":"Test","version":"1","kind":"filter"})";
    std::vector<Case> cases = {
        {"boucle sans fin", wasmtest::withFilter({0x03, 0x40, 0x0C, 0x00, 0x0B, 0x41, 0x00, 0x0B}), Error::Kind::Limit},
        {"bombe de mémoire", wasmtest::withFilter({0x03, 0x40, 0x41, 0x80, 0x04, 0x40, 0x00, 0x41, 0x7F, 0x47, 0x0D, 0x00, 0x0B, 0x00, 0x0B}),
         Error::Kind::Trap},
        {"memory.grow sans fin", wasmtest::withFilter({0x03, 0x40, 0x41, 0x01, 0x40, 0x00, 0x1A, 0x0C, 0x00, 0x0B, 0x41, 0x00, 0x0B}),
         Error::Kind::Limit},
        {"écriture hors limites", wasmtest::withFilter({0x41, 0x7C, 0x41, 0x00, 0x36, 0x02, 0x00, 0x41, 0x00, 0x0B}), Error::Kind::Trap},
        {"unreachable", wasmtest::withFilter({0x00, 0x0B}), Error::Kind::Trap},
        {"division par zéro", wasmtest::withFilter({0x41, 0x01, 0x41, 0x00, 0x6E, 0x0B}), Error::Kind::Trap},
        {"récursion sans fin", mod([](wasmtest::Options& o) {
             o.filter = {0x10, 0x04, 0x41, 0x00, 0x0B};
             o.extra = {{0x10, 0x04, 0x0B}};
         }),
         Error::Kind::Trap},
        {"code d'erreur", wasmtest::withFilter({0x41, 0x07, 0x0B}), Error::Kind::Failed},
        {"mauvaise version", mod([](wasmtest::Options& o) { o.version = 2; }), Error::Kind::Abi},
        {"mauvais manifeste", mod([](wasmtest::Options& o) { o.manifest = "not json"; }), Error::Kind::Manifest},
        {"identifiant invalide", mod([](wasmtest::Options& o) { o.manifest = R"({"id":"a b","name":"x","kind":"filter"})"; }), Error::Kind::Manifest},
        {"démarrage sans fin", mod([](wasmtest::Options& o) {
             o.extra = {{0x03, 0x40, 0x0C, 0x00, 0x0B, 0x0B}};
             o.startExtra = 0;
         }),
         Error::Kind::Limit},
        {"import WASI", mod([](wasmtest::Options& o) { o.import = true; }), Error::Kind::Abi},
        {"mémoire initiale énorme", mod([](wasmtest::Options& o) { o.memoryPages = 60000; }), Error::Kind::Limit},
        {"pas du WebAssembly", wasmtest::Bytes{'M', 'Z', 0x90, 0x00}, Error::Kind::Module},
        {"module tronqué", wasmtest::Bytes{0x00, 0x61, 0x73, 0x6D, 0x01, 0x00, 0x00, 0x00, 0x01, 0x05}, Error::Kind::Module},
    };
    (void)manifest;
    for (const Case& c : cases) {
        const auto t = std::chrono::steady_clock::now();
        Error err;
        auto p = Plugin::load(c.bytes, tight, &err);
        img::FloatImage v(32 * 24 * 4, 0.5f);
        const img::FloatImage before = v;
        const bool ran = p && p->apply(v, 32, 24, 0, 0, 32, 24, img::json::Value(), &err);
        const double secs = std::chrono::duration<double>(std::chrono::steady_clock::now() - t).count();
        const bool ok = !ran && err.kind == c.kind && v == before && secs < 10;
        if (!ok) std::printf("    %s : %s (%d, %.2f s)\n", c.what, err.text().c_str(), static_cast<int>(err.kind), secs);
        CHECK(ok);
    }
    // Un fichier natif est nommé dans le message
    {
        Error err;
        CHECK(!Plugin::load({0x7F, 'E', 'L', 'F', 0}, Limits{}, &err) && err.text().find("ELF") != std::string::npos);
    }
    // Dossier de modules : les bons sont installés, les mauvais signalés
    {
        namespace fs = std::filesystem;
        const fs::path dir = fs::temp_directory_path() / "imagine-plugins-test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        std::ofstream(dir / "a.wasm", std::ios::binary).write(reinterpret_cast<const char*>(invertBytes.data()), static_cast<std::streamsize>(invertBytes.size()));
        std::ofstream(dir / "b.WASM", std::ios::binary) << "pas du wasm";
        std::ofstream(dir / "c.txt") << "ignoré";
        const registry::FolderReport r = registry::loadFolder(dir.string());
        CHECK(r.loaded.size() == 1 && r.failed.size() == 1 && registry::get("org.photocraft.example.invert"));
        CHECK(registry::get("org.photocraft.example.invert")->source().find("a.wasm") != std::string::npos);
        registry::clear();
        fs::remove_all(dir);
    }
}

// Valeur d'une formule sur une image de w × h pixels gris 100 (alpha 200), au pixel (x, y), canal 0
static int ffValue(const std::string& formula, int x = 0, int y = 0, int w = 1, int h = 1, std::array<int, 8> ctl = {})
{
    std::string why;
    auto prog = img::ff::Program::compile({formula, "g", "b", "a"}, &why);
    if (!prog) {
        std::printf("    %s : %s\n", formula.c_str(), why.c_str());
        return -1000;
    }
    std::vector<uint8_t> in(static_cast<size_t>(w) * h * 4);
    for (size_t i = 0; i < in.size(); ++i) in[i] = i % 4 == 3 ? 200 : 100;
    uint8_t out[4];
    prog->run(in.data(), w, h, 4, ctl, x, y, 1, 1, 1, out);
    return out[0];
}

static void testSmartReplaceFit()
{
    // Un bord opaque du contenu reste opaque une fois réduit, même si sa largeur n'est pas un multiple du facteur
    // (PhotoCraft, #16932)
    Document c(34, 34);
    c.addLayer("Aplat");
    c.layer(0).pixels.fillRect({0, 0, 34, 34}, {200, 90, 40, 255});
    for (const double k : {0.25, 0.5, 0.75}) {
        const Layer l = smartLayerFromDocument(c, "Aplat", "a.imagine", homographyOf({k, 0, 0, k, 10, 10}));
        const int last = 10 + static_cast<int>(34 * k) - 1; // dernier pixel entièrement couvert
        for (const auto [x, y] : {std::pair{10, 10}, {last, 12}, {12, last}, {last, last}}) CHECK(l.pixelAt(x, y).a == 255);
    }
    // Convertir en calques : le masque d'un calque du contenu garde lui aussi son bord
    {
        Document m(60, 60);
        Document inner = c;
        inner.layer(0).mask = LayerMask(0);
        inner.layer(0).mask->pixels.fillRect({0, 0, 34, 34}, {255, 255, 255, 255});
        inner.layer(0).link = 1;
        m.addLayer("Objet");
        m.layer(0) = smartLayerFromDocument(inner, "Aplat", "a.imagine", homographyOf({0.25, 0, 0, 0.25, 4, 4}));
        m.layer(0).selected = true;
        m.addLayer("Autre");
        m.layer(1) = m.layer(0); // deux occurrences sélectionnées : converties ensemble
        m.layer(1).uid = newLayerUid();
        m.setActive(1);
        m.layer(0).selected = true;
        Layer& f = m.layer(1);
        editSmartFilters(f, m.bounds(), [](SmartObject& sm) {
            SmartFilter inv;
            inv.command = "filter.test", inv.name = "Vert";
            inv.fn = [](Plane& p, const Rect&, const Mask&) { p.pixels.fillRect({0, 0, 2, 2}, {0, 255, 0, 255}); return Rect{0, 0, 2, 2}; };
            sm.filters = {inv, inv};
            sm.filters[1].visible = false;
        });
        int lost = 0;
        CHECK(convertSelectedSmartToLayers(m, true, &lost) && lost == 1);
        CHECK(m.layerCount() == 2 && m.active() == 1 && !m.layer(0).smart && !m.layer(1).smart);
        CHECK(m.layer(1).pixelAt(m.layer(1).x, m.layer(1).y).g == 255); // filtre gardé dans les pixels
        uint8_t px[4] = {};
        const LayerMask& mask = *m.layer(0).mask;
        mask.pixels.readRect({11 - mask.x, 8 - mask.y, 1, 1}, px, 4);
        CHECK(px[0] == 255 && m.layer(0).link == 0); // l'objet n'était pas lié
    }
    // Remplacer le contenu : le nouveau remplit le cadre de l'ancien, autant de fois qu'on veut (#11529)
    Document d(80, 60);
    d.addLayer("Fond");
    const int i = d.addLayer("Objet");
    d.layer(i) = smartLayerFromDocument(c, "Aplat", "a.imagine", homographyOf({1, 0, 0, 0.5, 10, 8}));
    const Rect frame = contentBounds(d.layer(i));
    for (const auto [w, h] : {std::pair{17, 17}, {20, 5}, {34, 34}}) {
        Document n(w, h);
        n.addLayer("Vert");
        n.layer(0).pixels.fillRect({0, 0, w, h}, {0, 255, 0, 255});
        CHECK(replaceSmartContents(d, d.layer(i).smart->contentsId, std::make_shared<const Document>(n), false) == 1);
        CHECK(contentBounds(d.layer(i)) == frame && d.layer(i).pixelAt(20, 15).g == 255);
    }
    const auto* step = std::get_if<Homography>(&d.layer(i).smart->steps.front());
    CHECK(step && d.layer(i).smart->steps.size() == 1 && step->m[0] == 1 && step->m[4] == 0.5);
}

static void testFilterFactory()
{
    using namespace img::ff;
    // Priorités et opérations de FilterFoundry (parser.y, node.c)
    CHECK(ffValue("1 + 2 * 3") == 7);
    CHECK(ffValue("10 - 2 - 3") == 5);
    CHECK(ffValue("1 ? 2 : 0 ? 3 : 4") == 2 && ffValue("0 ? 2 : 0 ? 3 : 4") == 4);
    CHECK(ffValue("1 < 2 == 1") == 1);
    CHECK(ffValue("(1 | 2) && 0") == 0 && ffValue("1 | 2 && 0") == 0 && ffValue("4 & 6 | 1") == 5);
    CHECK(ffValue("-2 * -3") == 6 && ffValue("!0 + 1") == 2 && ffValue("~0 + 2") == 1);
    CHECK(ffValue("7 / 0") == 0 && ffValue("7 % 0") == 0 && ffValue("17 % 5") == 2);
    CHECK(ffValue("(1, 2) + 3") == 5 && ffValue("max(1, (2, 3))") == 3);
    CHECK(ffValue("1 << 33") == 2 && ffValue("0x1F") == 31 && ffValue("0xff + 0") == 255);
    CHECK(ffValue("300") == 255 && ffValue("-5") == 0); // résultat borné entre 0 et 255
    CHECK(ffValue("t + 9") == 9);                        // le temps de Premiere
    CHECK(ffValue("2 // commentaire\n + 3") == 5);
    // Variables : r g b a c du pixel, i u v, X Y Z, D, R…
    CHECK(ffValue("r") == 100 && ffValue("a") == 200 && ffValue("c") == 100 && ffValue("z + 7") == 7);
    CHECK(ffValue("i") == (76 * 100 + 150 * 100 + 29 * 100) / 256);
    CHECK(ffValue("u + 50") == 50 + (-19 * 100 - 37 * 100 + 56 * 100) / 256 && ffValue("v + 50") == 50 + (78 * 100 - 65 * 100 - 13 * 100) / 256);
    CHECK(ffValue("X * 10 + Y", 0, 0, 7, 3) == 73 && ffValue("Z") == 4 && ffValue("D / 8") == 128 && ffValue("R") == 255);
    CHECK(ffValue("x * 10 + y", 4, 2, 7, 3) == 42);
    CHECK(ffValue("rmax") == 255 && ffValue("xmax", 0, 0, 9, 2) == 9 && ffValue("tmax") == 1); // noms de FilterFoundry
    // Fonctions de Filter Factory 3.0.4 (tables et arrondis)
    CHECK(ffValue("cos(0) / 4") == 128 && ffValue("sin(256) / 4") == 128 && ffValue("cos(512) + 600") == 87);
    CHECK(ffValue("cos(-1024) / 4") == 128);
    CHECK(ffValue("c2d(1, 0)") == 0 && ffValue("c2d(0, 1) / 2") == 128 && ffValue("c2d(1, 1)") == 128 && ffValue("c2d(0, -1) + 300") == 44);
    CHECK(ffValue("c2d(-1, 0)") == 255); // 512, borné à 255
    CHECK(ffValue("c2d(-1, 0) / 4") == 128 && ffValue("c2d(-1, -1) + 400") == 16);
    CHECK(ffValue("c2m(3, 4)") == 5 && ffValue("c2m(-30, 40)") == 50 && ffValue("c2m(0, 0)") == 0);
    CHECK(ffValue("r2x(0, 100)") == 100 && ffValue("r2y(256, 100)") == 100 && ffValue("r2x(512, 100) + 200") == 100);
    CHECK(ffValue("sqr(100)") == 10 && ffValue("sqr(2)") == 1 && ffValue("sqr(65536) / 2") == 128);
    CHECK(ffValue("tan(128) / 8") == 128 && ffValue("tan(-128) + 1100") == 70); // tan(45°) = 1024 ; -1030 : la table de Filter Factory n'est pas symétrique
    CHECK(ffValue("tan(0)") == 0 && ffValue("tan(256)") == 0);           // cosinus nul : 0
    CHECK(ffValue("min(3, 9) + max(3, 9) + abs(-4) + dif(2, 7)") == 21);
    CHECK(ffValue("add(200, 100, 250)") == 250 && ffValue("sub(10, 30, 5)") == 20);
    CHECK(ffValue("mix(0, 200, 1, 4)") == 150 && ffValue("mix(1, 2, 3, 0)") == 0);
    CHECK(ffValue("scl(50, 0, 100, 0, 200)") == 100 && ffValue("scl(5, 3, 3, 0, 9)") == 0);
    CHECK(ffValue("ctl(1)", 0, 0, 1, 1, {0, 77}) == 77 && ffValue("ctl(9) + 3") == 3);
    CHECK(ffValue("val(0, 0, 100)", 0, 0, 1, 1, {255}) == 100 && ffValue("val(0, 10, 20)", 0, 0, 1, 1, {0}) == 10);
    // map(i, n) : la courbe des curseurs 2i (haut) et 2i + 1 (bas)
    CHECK(ffValue("map(0, 50)", 0, 0, 1, 1, {200, 100}) == 0 && ffValue("map(0, 250)", 0, 0, 1, 1, {200, 100}) == 255);
    CHECK(ffValue("map(0, 150)", 0, 0, 1, 1, {200, 100}) == 127);
    // Courbe descendante (bas > haut) : comptée depuis le haut, comme l'image map1 de Filter Factory pour Windows
    CHECK(ffValue("map(0, 66)", 0, 0, 1, 1, {65, 181}) == 253 && ffValue("map(0, 70)", 0, 0, 1, 1, {65, 181}) == 245);
    // Filter Factory évalue tous les opérandes de ?:, && et || (images conditional_eval de FilterFoundry)
    CHECK(ffValue("(0 ? put(7, 1) : 0), get(1)") == 7 && ffValue("(1 || put(9, 2)), get(2)") == 9);
    CHECK(ffValue("(0 && put(5, 3)), get(3)") == 5 && ffValue("1 ? 4 : put(6, 4)") == 4);
    // Bornes de FilterFoundry, avec les valeurs de Filter Factory
    CHECK(ffValue("dmax / 8") == 128 && ffValue("dmin + 3") == 3 && ffValue("umin + vmin + 4") == 4 && ffValue("umax") == 255);
    CHECK(ffValue("put(42, 3), get(3)") == 42 && ffValue("get(300)") == 255 && ffValue("get(-1)") == 0); // hors des cases : i
    CHECK(ffValue("pow(2, 7)") == 128);
    // src, rad, cnv : coordonnées bornées à la zone filtrée
    {
        auto prog = Program::compile({"src(x + 1, y, 0)", "rad(0, 0, 1)", "cnv(0,0,0,0,2,0,0,0,0,1)", "src(x, y, 7) + 5"}, nullptr);
        CHECK(prog && !prog->stateful());
        const uint8_t in[3 * 4] = {10, 20, 30, 255, 40, 50, 60, 255, 70, 80, 90, 255};
        uint8_t out[3 * 4];
        CHECK(prog && prog->run(in, 3, 1, 4, {}, 0, 0, 3, 1, 1, out));
        CHECK(out[0] == 40 && out[4] == 70 && out[8] == 70); // bord répété
        CHECK(out[1] == 50 && out[5] == 50);                 // rad : le centre (X / 2)
        CHECK(out[2] == 60 && out[6] == 120 && out[10] == 180);
        CHECK(out[3] == 5); // couche hors de Z : 0
    }
    // d et m : depuis le centre de la zone filtrée
    CHECK(ffValue("d + 100", 9, 5, 10, 10) == 100 && ffValue("m", 9, 5, 10, 10) == 4 && ffValue("d / 2", 5, 9, 10, 10) == 128);
    CHECK(ffValue("M", 0, 0, 6, 8) == 5);
    // rnd : même suite d'une fois à l'autre, dans les bornes ; rst change la graine
    {
        auto prog = Program::compile({"rnd(0, 255)", "rnd(10, 20)", "rst(x) + rnd(0, 255)", "a"}, nullptr);
        CHECK(prog && prog->stateful());
        std::vector<uint8_t> in(64 * 4, 0), a(in.size()), b(in.size());
        prog->run(in.data(), 64, 1, 4, {}, 0, 0, 64, 1, 1, a.data());
        prog->run(in.data(), 64, 1, 4, {}, 0, 0, 64, 1, 1, b.data());
        CHECK(a == b);
        bool varied = false, inRange = true;
        for (int i = 0; i < 64; ++i) {
            varied |= a[static_cast<size_t>(i) * 4] != a[0];
            inRange &= a[static_cast<size_t>(i) * 4 + 1] >= 10 && a[static_cast<size_t>(i) * 4 + 1] <= 20;
        }
        CHECK(varied && inRange);
    }
    // Erreurs : la couche, la position et la cause
    {
        std::string why;
        CHECK(!Program::compile({"r", "g +", "b", "a"}, &why) && why.find("V") != std::string::npos);
        CHECK(!Program::compile({"r", "g", "foo(1)", "a"}, &why) && why.find("foo") != std::string::npos);
        CHECK(!Program::compile({"r", "g", "b", "src(1, 2)"}, &why) && why.find("src") != std::string::npos);
        CHECK(!Program::compile({"r", "g", "b", "e"}, &why));
        CHECK(!Program::compile({"r", "g", "b", ""}, &why));
        CHECK(!Program::compile({"1 ? 2", "g", "b", "a"}, &why));
        CHECK(!Program::compile({"min(1, 2 ? 3, 4 : 5)", "g", "b", "a"}, &why)); // virgule : séparateur d'arguments
        CHECK(Program::compile({"min(1, (2 ? 3, 4 : 5))", "g", "b", "a"}, &why));
    }
    // Curseurs lus par les formules
    {
        auto prog = Program::compile({"ctl(2) + val(5, 0, 9)", "map(1, g)", "b", "a"}, nullptr);
        CHECK(prog && prog->ctlUsed()[2] && prog->ctlUsed()[5] && !prog->ctlUsed()[0] && prog->mapUsed()[1] && !prog->mapUsed()[0]);
        auto any = Program::compile({"ctl(x)", "g", "b", "a"}, nullptr);
        CHECK(any && any->ctlUsed()[7]);
    }
    // Plans : sans transparence, alpha inchangé et a = 0 ; gris : une couche, copiée dans le vert et le bleu
    {
        auto prog = Program::compile({"a + 3", "Z", "b + 1", "0"}, nullptr);
        const uint8_t in[4] = {9, 8, 7, 130};
        uint8_t out[4];
        prog->run(in, 1, 1, 3, {}, 0, 0, 1, 1, 1, out);
        CHECK(out[0] == 3 && out[1] == 3 && out[2] == 8 && out[3] == 130);
        prog->run(in, 1, 1, 1, {}, 0, 0, 1, 1, 1, out);
        CHECK(out[0] == 3 && out[1] == 3 && out[2] == 3 && out[3] == 130);
    }
    // Échantillonnage (aperçu) : un pixel sur deux, avec les coordonnées de la pleine taille
    {
        auto prog = Program::compile({"x * 10", "y * 10", "X", "a"}, nullptr);
        std::vector<uint8_t> in(8 * 6 * 4, 255), out(2 * 2 * 4);
        prog->run(in.data(), 8, 6, 4, {}, 2, 1, 2, 2, 3, out.data());
        CHECK(out[0] == 20 && out[1] == 10 && out[4] == 50 && out[9] == 40 && out[2] == 8);
    }

    // Lecture d'un .8bf de Windows, de Mac OS et de Premiere
    for (int variant = 0; variant < 3; ++variant) {
        ffbuild::Spec spec;
        spec.mac = variant == 1;
        spec.premiere = variant == 2;
        spec.copyright = "Ligne 1\r\nLigne 2";
        spec.mapUsed[1] = true;
        spec.ctlUsed[0] = true;
        spec.formula = {"255 - r", "ctl(0)", "map(1, b)", "a"};
        std::string why;
        const auto parm = readPlugin(ffbuild::plugin(spec), &why);
        CHECK(parm.has_value());
        if (!parm) continue;
        CHECK(parm->title == "Négatif" && parm->author == "Les tests");
        CHECK(parm->copyright == "Ligne 1\nLigne 2");
        CHECK(parm->category == (spec.premiere ? "Filter Factory" : "Essais"));
        CHECK(parm->formula == spec.formula && parm->val == spec.val && parm->popDialog);
        CHECK(parm->mapUsed[1] && !parm->mapUsed[0] && parm->ctlUsed[0] && !parm->ctlUsed[1]);
        CHECK(parm->mapLabel[1] == "Table B" && parm->ctlLabel[0] == "Force");
    }
    {
        std::string why;
        CHECK(!readPlugin({'M', 'Z', 0, 0, 1, 0, 0, 0}, &why) && why.find("PARM") != std::string::npos);
        std::vector<uint8_t> cut = ffbuild::plugin({});
        cut.resize(0x1235 + 0x2000); // ressource tronquée
        CHECK(!readPlugin(cut, &why));
    }
    // Fichier de réglages : 8 valeurs bornées, formules sur plusieurs lignes, échappements
    {
        const std::string text = "%RGB-1.0\n1\n2\n300\n-4\n5\n6\n7\n8\nr +\n  1\n\ng\n\nb\\\\\n\na\n";
        const std::vector<uint8_t> bytes(text.begin(), text.end());
        std::string why;
        auto parm = readSettings(bytes, false, &why);
        CHECK(parm && parm->settings && parm->val[2] == 255 && parm->val[3] == 0 && parm->val[7] == 8);
        CHECK(parm && parm->formula[0] == "r +  1" && parm->formula[1] == "g" && parm->formula[2] == "b\\" && parm->formula[3] == "a");
        auto pff = readSettings(bytes, true, &why); // Premiere : B, V, R, A
        CHECK(pff && pff->formula[0] == "b\\" && pff->formula[2] == "r +  1");
        CHECK(!readSettings({'x', '\n'}, false, &why));
        const std::string few = "%RGB-1.0\n1\n2\n3\n4\n5\n6\n7\n8\nr\n\ng\n";
        CHECK(!readSettings(std::vector<uint8_t>(few.begin(), few.end()), false, &why));
    }

    // Dans le registre des modules : manifeste, curseurs, application
    {
        using namespace img::plugin;
        ffbuild::Spec spec;
        spec.mapUsed[1] = true; // curseurs 2 et 3
        spec.ctlUsed[0] = true;
        spec.ctlUsed[5] = true;
        spec.formula = {"ctl(0)", "ctl(5) + ctl(7)", "map(1, b)", "a"};
        Error e;
        auto p = Plugin::loadFilterFactory(ffbuild::plugin(spec), "/tmp/Mon filtre (v2).8bf", &e);
        CHECK(p && p->filterFactory());
        if (p) {
            const Manifest& m = p->manifest();
            CHECK(m.id == "ff.Mon_filtre__v2_" && m.name == "Négatif" && p->category() == "Essais" && m.canvasArea && m.overlap == 0);
            CHECK(m.description == "(c) Imagine\nLes tests");
            CHECK(m.params.size() == 4 && m.params[0].name == "ctl0" && m.params[0].label == "Force" && m.params[0].def == 10);
            CHECK(m.params[1].name == "ctl2" && m.params[1].label == "Table B" && m.params[2].name == "ctl3" && m.params[2].label == "");
            CHECK(m.params[3].name == "ctl5" && m.params[3].label == "C5" && m.params[3].max == 255);
            FloatImage px(2 * 4, 0.5f);
            CHECK(p->apply(px, 2, 1, 0, 0, 2, 1, *img::json::parse(R"({"ctl0":51,"ctl5":102})"), &e));
            CHECK(std::lround(px[0] * 255) == 51 && std::lround(px[1] * 255) == 102 + 80); // ctl(7) : la valeur du filtre
            CHECK(!p->apply(px, 2, 1, 0, 0, 2, 1, *img::json::parse(R"({"ctl0":"x"})"), &e) && e.kind == Error::Kind::Params);
            std::vector<uint8_t> in(4 * 4, 0), out(4);
            CHECK(p->applySampled(in.data(), 2, 2, 4, img::json::Value::object(), 1, 1, 1, 1, 1, out.data(), &e) && out[0] == 10);
        }
        spec.popDialog = false; // sans boîte : appliqué avec ses valeurs
        auto quiet = Plugin::loadFilterFactory(ffbuild::plugin(spec), "q.8bf", &e);
        CHECK(quiet && quiet->manifest().params.empty());
        spec.formula[1] = "g +";
        CHECK(!Plugin::loadFilterFactory(ffbuild::plugin(spec), "bad.8bf", &e) && e.kind == Error::Kind::Module && e.message.find("V") != std::string::npos);
        const std::string afs = ffbuild::settings({1, 2, 3, 4, 5, 6, 7, 8}, {"ctl(3)", "map(0, g)", "b", "a"});
        auto s = Plugin::loadFilterFactory(std::vector<uint8_t>(afs.begin(), afs.end()), "dir/Bleu.afs", &e);
        CHECK(s && s->manifest().name == "Bleu" && s->category() == "Filter Factory" && s->manifest().params.size() == 3);
        CHECK(s && s->manifest().params[0].name == "ctl0" && s->manifest().params[0].label == "Table 0" && s->manifest().params[2].label == "Contrôle 3");
    }
    // Dossier : .8bf, .afs et .txt de Filter Factory installés ; un .8bf compilé signalé ; un autre .txt ignoré
    {
        namespace fs = std::filesystem;
        using namespace img::plugin;
        const fs::path dir = fs::temp_directory_path() / "imagine-ff-test";
        fs::remove_all(dir);
        fs::create_directories(dir);
        const auto bin = ffbuild::plugin({});
        std::ofstream(dir / "a.8bf", std::ios::binary).write(reinterpret_cast<const char*>(bin.data()), static_cast<std::streamsize>(bin.size()));
        std::ofstream(dir / "b.afs", std::ios::binary) << ffbuild::settings({}, {"r", "g", "b", "a"});
        std::ofstream(dir / "c.txt", std::ios::binary) << ffbuild::settings({}, {"r", "g", "b", "a"});
        std::ofstream(dir / "d.txt") << "notes";
        std::ofstream(dir / "e.8bf", std::ios::binary) << "MZ du vrai code";
        const registry::FolderReport r = registry::loadFolder(dir.string());
        CHECK(r.loaded.size() == 3 && r.failed.size() == 1 && registry::get("ff.a") && registry::get("ff.c"));
        CHECK(r.failed.size() == 1 && r.failed[0].first.find("e.8bf") != std::string::npos);
        registry::clear();
        fs::remove_all(dir);
    }
}

void testAdjustmentBrush()
{
    // Valeurs de départ des calques du Pinceau de réglage (relevées par PhotoCraft) : déjà visibles
    using K = Adjustment::Kind;
    const Adjustment lv = adjustmentBrushStart(K::Levels);
    CHECK(lv.kind == K::Levels && std::abs(lv.levelsMaster.inBlack * 255 - 20) < 1e-3f && std::abs(lv.levelsMaster.inWhite * 255 - 220) < 1e-3f);
    const Adjustment cv = adjustmentBrushStart(K::Curves);
    CHECK(cv.curveMaster.size() == 3 && std::abs(cv.curveMaster[1].second * 255 - 191) < 1e-3f);
    CHECK(adjustmentBrushStart(K::Exposure).exposure == 1 && adjustmentBrushStart(K::Vibrance).vibrance == 100);
    CHECK(adjustmentBrushStart(K::HueSaturation).saturation == 30);
    CHECK((adjustmentBrushStart(K::ColorBalance).balance[1] == std::array<float, 3>{20, -15, 15}));
    CHECK(adjustmentBrushStart(K::ChannelMixer).mixer[0][0] == 0.8f && adjustmentBrushStart(K::SelectiveColor).selective[0][1] == 100);
    CHECK(adjustmentBrushStart(K::Posterize).levels == 4 && adjustmentBrushStart(K::Threshold).threshold == 128);
    // Niveaux de départ : un gris moyen change
    {
        Plane p;
        p.pixels.fillRect({0, 0, 1, 1}, {100, 100, 100, 255});
        applyAdjustment(p, {0, 0, 1, 1}, lv, Mask{});
        CHECK(p.pixels.pixel(0, 0).r != 100);
    }

    // Incrustation : magenta à 50 % là où le masque du calque de réglage actif révèle le réglage
    Document d(20, 10);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 20, 10}, {0, 0, 0, 255});
    const int adj = d.addLayer("Niveaux 1");
    d.layer(adj).adjustment = std::make_shared<const Adjustment>(Adjustment{.kind = K::Invert});
    d.layer(adj).mask = LayerMask(0);
    d.layer(adj).mask->pixels.fillRect({10, 0, 10, 10}, {255, 255, 255, 255});
    d.setActive(adj);
    CHECK(viewIsPlain(d));
    d.maskTint = true;
    CHECK(!viewIsPlain(d));
    std::vector<uint8_t> out(20 * 10 * 4);
    compositeView(d, d.bounds(), out.data(), 20 * 4);
    CHECK(out[0] == 0 && out[1] == 0 && out[2] == 0);                   // masqué : l'image seule (noir)
    const uint8_t* shown = &out[15 * 4];                                 // révélé : le négatif (blanc) teinté de magenta
    CHECK(shown[0] == 255 && shown[1] == 127 && shown[2] == 255 && shown[3] == 255);
    d.setActive(0); // un calque de pixels actif : pas d'incrustation
    CHECK(viewIsPlain(d));
}

// Tracé passé par une déformation : coupé où elle le courbe, plis colinéaires compris (PhotoCraft 4e73c1a6e3, 61609df4e0)
void testBendPath()
{
    Path square = rectShape(0, 0, 10, 10);
    bendPath(square, [](double x, double y) { return std::pair{x + y * 0.5, y}; });
    CHECK(square.subpaths[0].knots.size() == 4 && square.subpaths[0].closed);
    Path bent = rectShape(0, 0, 10, 10);
    const auto bend = [](double x, double y) { return std::pair{x, y - (x - 5) * (x - 5) * 0.2}; };
    bendPath(bent, bend, 0.01);
    CHECK(bent.subpaths[0].knots.size() > 4);
    for (const PathPoint& q : flatten(bent.subpaths[0], 0.01))
        if (q.y <= 0) CHECK(std::abs(q.y + (q.x - 5) * (q.x - 5) * 0.2) < 0.05);
    // Une droite repliée sur elle-même au-delà de son bout
    for (const double sign : {-1.0, 1.0}) {
        Path line;
        line.subpaths.push_back({false, {Knot::corner(0, 0), Knot::corner(10, 0)}});
        bendPath(line, [sign](double x, double y) { return std::pair{sign > 0 ? 5 * x - 0.4 * x * x : 0.4 * x * x - 3 * x, y}; }, 0.001);
        double extreme = 0;
        for (const PathPoint& q : flatten(line.subpaths[0], 0.001)) extreme = sign > 0 ? std::max(extreme, q.x) : std::min(extreme, q.x);
        CHECK(std::abs(extreme - (sign > 0 ? 15.625 : -5.625)) < 0.01 && !line.subpaths[0].closed);
    }
}

// Sélection d'objet sans « Contour net » (PhotoCraft, object_hard_edge_tests.rs, 14198a29e5)
void testSoftObjectEdge()
{
    const auto block = [](Rect r) { return QuickRegion{r, std::vector<uint8_t>(static_cast<size_t>(r.w) * r.h, 255)}; };
    const auto at = [](const QuickRegion& r, int x, int y) -> int {
        return r.bounds.contains(x, y) ? r.coverage[static_cast<size_t>(y - r.bounds.y) * r.bounds.w + (x - r.bounds.x)] : 0;
    };
    QuickRegion r = softenObjectEdge(block({0, 0, 4, 4}), 10, 10); // au coin du document : plein de ces côtés
    CHECK(r.bounds == Rect(0, 0, 6, 6) && r.coverage.size() == 36);
    CHECK(at(r, 0, 0) == 255 && at(r, 3, 0) == 255 && at(r, 4, 0) == 23 && at(r, 5, 0) == 10);
    CHECK(at(r, 0, 3) == 251 && at(r, 0, 4) == 32 && at(r, 0, 5) == 8);
    CHECK(softenObjectEdge(block({4, 4, 2, 2}), 10, 10).bounds == Rect(3, 3, 4, 4));
    r = softenObjectEdge(block({7, 7, 3, 3}), 10, 10);
    CHECK(r.bounds == Rect(6, 6, 4, 4) && at(r, 9, 9) == 255);
    // Le rectangle mesuré : un bord de 43, 213 devient 176 à gauche, 197 en haut, 255, 65, 1 à droite et en bas
    QuickRegion found = block({59, 49, 82, 62});
    for (int y = 0; y < 62; ++y)
        for (int x = 0; x < 82; ++x) {
            const int d = std::min({x, y, 81 - x, 61 - y});
            if (d < 2) found.coverage[static_cast<size_t>(y) * 82 + x] = d == 0 ? 43 : 213;
        }
    r = softenObjectEdge(found, 200, 160);
    CHECK(r.bounds == Rect(59, 49, 83, 63));
    CHECK(at(r, 58, 80) == 0 && at(r, 59, 80) == 176 && at(r, 60, 80) == 255 && at(r, 100, 49) == 197 && at(r, 100, 50) == 255);
    CHECK(at(r, 139, 80) == 255 && at(r, 140, 80) == 65 && at(r, 141, 80) == 1 && at(r, 142, 80) == 0);
    CHECK(at(r, 100, 109) == 255 && at(r, 100, 110) == 65 && at(r, 100, 111) == 1);
}

// Cadre de l'outil Recadrage : poignées, redressement, lignes de composition, remplissage (PhotoCraft, geometry/crop.rs et
// crop_content_aware_layers.rs, 14198a29e5)
void testCropFrame()
{
    const auto is = [](const CropFrame& f, double x0, double y0, double x1, double y1) {
        return std::abs(f.x0 - x0) < 1e-9 && std::abs(f.y0 - y0) < 1e-9 && std::abs(f.x1 - x1) < 1e-9 && std::abs(f.y1 - y1) < 1e-9;
    };
    const CropFrame r{20, 20, 100, 60};
    CHECK(is(resizedCrop(r, 3, 20, 10, 0, false, false), 20, 20, 120, 60));
    CHECK(is(resizedCrop(r, 4, 40, 10, 0, false, false), 20, 20, 140, 70));
    CHECK(is(resizedCrop({20, 20, 140, 70}, 0, -10, -20, 2.4, false, false), -28, 0, 140, 70)); // la plus grande étendue l'emporte
    CHECK(is(resizedCrop({40, 20, 80, 60}, 3, 10, 0, 0, false, true), 30, 20, 90, 60));
    CHECK(is(resizedCrop({40, 20, 80, 60}, 3, 20, 0, 1, false, false), 40, 10, 100, 70));
    CHECK(is(resizedCrop({20, 20, 60, 60}, 3, -50, 0, 0, false, false), 10, 20, 20, 60)); // retourné
    const CropFrame diagonal = resizedCrop({0, 0, 800, 500}, 4, -100, -50, 0, true, false);
    CHECK(std::abs(diagonal.width() - 705.6) < 0.1 && std::abs(diagonal.height() - 441) < 0.1);
    // Un cadre tourné d'un quart de tour : la poignée suit les axes du cadre, le bord opposé ne bouge pas
    const CropFrame quarter = resizedCrop({0, 0, 100, 50, 90}, 3, 0, 20, 0, false, false);
    CHECK(std::abs(quarter.width() - 120) < 1e-9 && std::abs(quarter.height() - 50) < 1e-9);
    CHECK(std::abs(quarter.corner(7).y - CropFrame{0, 0, 100, 50, 90}.corner(7).y) < 1e-9);
    CHECK(is(drawnCrop({10, 10}, {30, 20}, 1, false, false), 10, 10, 30, 30) && is(drawnCrop({10, 10}, {30, 0}, 0, true, true), -10, -10, 30, 30));
    CHECK(is(cropAtRatio({0, 0, 400, 300}, 1), 50, 0, 350, 300) && is(cropAtRatio({0, 0, 400, 300}, 2), 0, 50, 400, 250));
    CHECK(turnedCrop({0, 0, 100, 100}, {100, 50}, {50 + 50 * std::cos(0.2), 50 + 50 * std::sin(0.2)}, 15).angle == 15);

    CHECK(std::abs(*levelAngle({0, 0}, {100, 10}) - 5.710593) < 1e-5 && std::abs(*levelAngle({100, 10}, {0, 0}) - 5.710593) < 1e-5);
    CHECK(std::abs(*levelAngle({0, 0}, {10, 100}) + 5.710593) < 1e-5 && *levelAngle({0, 0}, {10, 10}) == 45 && !levelAngle({3, 3}, {3, 3}));
    for (const double deg : {-45.0, -10.0, 3.0, 10.0, 30.0, 45.0, 90.0}) {
        const CropFrame f = *fittedCrop({0, 0, 200, 100}, 200, 100, deg);
        const auto inside = [](const CropFrame& b) {
            bool in = true;
            for (int i = 0; i < 8; i += 2) in = in && b.corner(i).x >= -1e-6 && b.corner(i).y >= -1e-6 && b.corner(i).x <= 200 + 1e-6 && b.corner(i).y <= 100 + 1e-6;
            return in;
        };
        CHECK(inside(f) && std::abs(f.width() / f.height() - 2) < 1e-9 && f.angle == deg);
        CHECK(!inside(CropFrame{100 - f.width() * 0.505, 50 - f.height() * 0.505, 100 + f.width() * 0.505, 50 + f.height() * 0.505, deg}));
    }
    CHECK(is(*fittedCrop({10, 10, 110, 110}, 200, 100, 0), 50, 0, 150, 100) && !fittedCrop({1, 1, 1, 5}, 200, 100, 0));

    const auto lines = cropGuideLines(CropGuide::Grid, 0, 200, 100, 48);
    CHECK(lines.size() == 8 && std::abs(lines[0][0].x * 200 - 4) < 1e-9 && std::abs(lines[4][0].x * 200 - 196) < 1e-9 && std::abs(lines[5][0].y * 100 - 2) < 1e-9);
    CHECK(std::abs(cropGuideLines(CropGuide::GoldenRatio, 0, 300, 200)[0][0].x - 0.381966) < 1e-6);
    const auto triangle = cropGuideLines(CropGuide::Triangle, 1, 300, 200);
    CHECK(triangle.size() == 3 && triangle[0][0] == PointD(1, 0) && triangle[0][1] == PointD(0, 1));
    CHECK(cropGuideLines(CropGuide::Thirds, 0, 0.5, 200).empty());
    // Les huit spirales : coin de départ et œil (crop_spiral_orientations.rs)
    const double spiral[8][4] = {{0, 1, 0.72, 0.72}, {0, 0, 0.28, 0.72}, {1, 0, 0.72, 0.72}, {1, 1, 0.72, 0.28},
                                 {0, 1, 0.28, 0.28}, {0, 0, 0.72, 0.28}, {1, 0, 0.28, 0.28}, {1, 1, 0.28, 0.72}};
    for (int o = 0; o < 8; ++o) {
        const auto line = cropGuideLines(CropGuide::GoldenSpiral, o, 600, 400).at(0);
        CHECK(std::abs(line.front().x - spiral[o][0]) < 1e-9 && std::abs(line.front().y - spiral[o][1]) < 1e-9);
        CHECK(std::abs(line.back().x - spiral[o][2]) < 0.01 && std::abs(line.back().y - spiral[o][3]) < 0.01);
    }

    // Remplissage : la bande ajoutée à droite prolonge l'arrière-plan et le calque actif, pas les autres
    const auto scene = [](int active) {
        Document d(100, 60);
        d.addLayer("Arrière-plan");
        d.layer(0).pixels.fillRect({0, 0, 100, 60}, {255, 255, 255, 255});
        d.layer(0).background = true;
        for (const auto& [x, w, color] : {std::tuple{0, 100, Rgba8{255, 0, 0, 255}}, std::tuple{75, 25, Rgba8{0, 0, 255, 255}}}) {
            const int i = d.addLayer("Calque");
            d.layer(i).pixels.fillRect({x, 0, w, 60}, color);
        }
        d.setActive(active);
        return d;
    };
    const auto near = [](Rgba8 c, int r, int g, int b) { return std::abs(c.r - r) < 16 && std::abs(c.g - g) < 16 && std::abs(c.b - b) < 16 && c.a > 240; };
    Document d = scene(2);
    CHECK(cropToFrame(d, {0, 0, 112, 60}, true, true).filled && d.width() == 112);
    CHECK(near(d.layer(0).pixelAt(106, 30), 255, 255, 255) && near(d.layer(2).pixelAt(106, 30), 0, 0, 255) && d.layer(1).pixelAt(106, 30).a == 0);
    CHECK(d.layer(2).pixelAt(74, 30).a == 0 && d.layer(2).pixelAt(75, 30).a == 255);
    d = scene(1);
    CHECK(!cropToFrame(d, {10, 10, 90, 50}, true, true).filled && d.width() == 80 && d.height() == 40);
    // Tourné : les coins découverts prennent la couleur voisine ; sans remplissage ils restent transparents
    d = scene(1);
    const CropResult turned = cropToFrame(d, {0, 0, 100, 60, 10}, true, true);
    CHECK(turned.filled && d.width() == 100 && near(d.layer(1).pixelAt(1, 1), 255, 0, 0) && near(d.layer(1).pixelAt(98, 58), 255, 0, 0));
    const PointF center = turned.map.map(50, 30);
    CHECK(std::abs(center.x - 50) < 1 && std::abs(center.y - 30) < 1);
    d = scene(1);
    cropToFrame(d, {0, 0, 100, 60, 10}, true, false);
    CHECK(d.layer(1).pixelAt(1, 58).a == 0 || d.layer(1).pixelAt(1, 1).a == 0);
}

// Calques glissés d'un plan de travail à l'autre (PhotoCraft, auto_nest)
void testAutoNest()
{
    Document d(400, 100);
    const auto board = [&](int x) {
        Layer b;
        b.group = true;
        b.name = "Plan";
        b.artboard = Artboard{};
        b.artboard->rect = {x, 0, 100, 100};
        std::vector<Layer> layers = d.layers();
        layers.push_back(b);
        d.restore(std::move(layers), static_cast<int>(d.layerCount()), {});
        return d.layerCount() - 1;
    };
    board(0);
    board(200);
    const auto square = [&](int x, const char* name) {
        Layer l;
        l.name = name;
        l.pixels.fillRect({x, 10, 20, 20}, {255, 0, 0, 255});
        std::vector<Layer> layers = d.layers();
        layers.push_back(l);
        d.restore(std::move(layers), static_cast<int>(d.layerCount()), {});
    };
    const auto at = [&](const char* name) {
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).name == name) return i;
        return -1;
    };
    const auto move = [&](const char* name, int dx) {
        d.moveLayerBy(at(name), dx, 0);
        return autoNest(d, {at(name)});
    };
    square(10, "a");
    CHECK(autoNest(d, {at("a")}) && d.validTree()); // sur le premier plan : il y entre
    CHECK(artboardOf(d, at("a")) == 1 && d.layer(at("a")).depth == 1 && d.layer(d.active()).name == "a");
    CHECK(!move("a", 85) && artboardOf(d, at("a")) == 1); // centre dehors, mais il touche encore le plan
    CHECK(move("a", 100) && d.layer(artboardOf(d, at("a"))).artboard->rect.x == 200); // 195 à 215 : centre dans le second
    CHECK(move("a", -60) && artboardOf(d, at("a")) == -1 && at("a") == d.layerCount() - 1); // aucun plan : le premier niveau
    // Un calque écrêté suit sa base ; seul, il ne bouge pas
    square(135, "b");
    d.layer(at("b")).clipped = true;
    CHECK(!autoNest(d, {at("b")}));
    CHECK(move("a", -100) && artboardOf(d, at("b")) == artboardOf(d, at("a")) && at("b") == at("a") + 1 && d.layer(at("b")).clipped);
    CHECK(d.validTree());
    // Tout verrouiller garde le calque, ou ferme le plan
    d.layer(at("a")).locks = LockAll;
    CHECK(!move("a", 200));
    d.layer(at("a")).locks = 0;
    // Un plan caché ne prend rien ; un plan déplacé prend les calques libres qu'il couvre
    square(290, "c");
    const int second = [&] { int k = -1; for (int i = 0; i < d.layerCount(); ++i) if (d.layer(i).artboard && d.layer(i).artboard->rect.x == 200) k = i; return k; }();
    d.layer(second).visible = false;
    CHECK(!autoNest(d, {at("c")}));
    d.layer(second).visible = true;
    CHECK(autoNest(d, {second}) && artboardOf(d, at("c")) >= 0);
}

// Ajustements d'un cadre (PhotoCraft, layer.frame.fit) : remplir, adapter le cadre, centrer ; image mise dans un cadre
void testFrameFit()
{
    Document d(100, 100);
    d.addLayer("Fond");
    const int f = makeFrame(d, rectShape(10, 10, 40, 20), std::nullopt, "Cadre 1");
    CHECK(!fitFrame(d, f, FrameFit::Fill)); // vide
    Document image(20, 20);
    image.addLayer("i");
    image.layer(0).pixels.fillRect({0, 0, 20, 20}, {255, 0, 0, 255});
    const int c = putInFrame(d, f, smartLayerFromDocument(image, "i", "i.png"));
    CHECK(d.validTree() && frameContent(d, c + 1) == c && d.active() == c + 1);
    // 20 × 20 dans 40 × 20 : agrandie deux fois, centrée
    Rect b = contentBounds(d.layer(c));
    CHECK(b.x == 10 && b.y == 0 && b.w == 40 && b.h == 40);
    d.layer(c).x += 7;
    CHECK(fitFrame(d, c + 1, FrameFit::Center) && contentBounds(d.layer(c)).x == 10);
    CHECK(fitFrame(d, c + 1, FrameFit::FrameToContent));
    CHECK((*d.layer(c + 1).vmask->path.controlBounds() == std::array<double, 4>{10, 0, 50, 40}));
    // Une autre image remplace la première
    CHECK(putInFrame(d, c + 1, smartLayerFromDocument(image, "j", "j.png")) == c && d.layerCount() == 3 && d.layer(c).name == "j");
    // Un calque de pixels
    d.layer(c) = Layer();
    d.layer(c).depth = 1;
    d.layer(c).pixels.fillRect({0, 0, 80, 80}, {0, 255, 0, 255});
    CHECK(fitFrame(d, c + 1, FrameFit::Fill));
    b = contentBounds(d.layer(c));
    CHECK(b.x == 10 && b.y == 0 && b.w == 40 && b.h == 40);
    CHECK(!frameLocked(d, c + 1));
    d.layer(c + 1).locks = LockPosition;
    CHECK(frameLocked(d, c + 1));
}

void testFrames()
{
    // Cadre autour d'un calque : le calque devient son image, découpée par la forme du cadre
    Document d(40, 20);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 40, 20}, {255, 255, 255, 255});
    const int red = d.addLayer("Rouge");
    d.layer(red).pixels.fillRect({0, 0, 40, 20}, {255, 0, 0, 255});
    const int f = makeFrame(d, rectShape(10, 5, 10, 10), std::nullopt, "Cadre Rouge", red);
    CHECK(f == 2 && d.active() == 2 && d.layer(f).frame && d.layer(f).group && !d.layer(f).expanded);
    CHECK(d.layer(red).depth == 1 && frameContent(d, f) == red && frameOf(d, red) == f && frameOf(d, 0) == -1);
    CHECK(d.validTree());
    std::vector<uint8_t> px(4);
    d.composite({12, 8, 1, 1}, px.data(), 4);
    CHECK(px[0] == 255 && px[1] == 0); // dans le cadre : l'image
    d.composite({2, 2, 1, 1}, px.data(), 4);
    CHECK(px[0] == 255 && px[1] == 255); // hors du cadre : le fond
    CHECK(frameAt(d, 12, 8) == f && frameAt(d, 2, 2) == -1);
    // Un nouveau calque, l'image active, va au-dessus du cadre et non dedans
    d.setActive(red);
    const int above = d.addLayer("Calque 2");
    CHECK(above == 3 && d.layer(above).depth == 0 && frameContent(d, f) == red);
    d.removeLayer(above);
    // Cadre vide avec un contour : le contour seul, au-dessus du calque actif
    d.setActive(0);
    ShapeStroke st;
    st.width = 2;
    st.color = {0, 0, 1};
    st.align = StrokeAlign::Inside;
    const int e = makeFrame(d, rectShape(30, 5, 8, 8), st, "Cadre 1");
    CHECK(e == 1 && frameContent(d, e) == -1 && d.layer(e).depth == 0);
    d.composite({30, 8, 1, 1}, px.data(), 4);
    CHECK(px[2] == 255 && px[0] == 0); // le bord : le contour bleu
    d.composite({34, 9, 1, 1}, px.data(), 4);
    CHECK(px[0] == 255 && px[1] == 255 && px[2] == 255); // l'intérieur d'un cadre vide : transparent
    // Supprimer les calques vides garde le cadre vide
    deleteEmptyLayers(d);
    CHECK(d.layerCount() == 4 && d.layer(e).frame);
    // Enregistrement : le cadre et son contour sont relus
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.layerCount() == 4 && back.layer(e).frame && back.layer(e).stroke && back.layer(3).frame && !back.layer(0).frame);
}

// Sommets du maillage qui ne sont sur aucun bord
std::vector<std::array<double, 2>> puppetInterior(const img::PuppetMesh& m)
{
    std::map<std::pair<int, int>, int> edges;
    for (const auto& t : m.tris)
        for (size_t k = 0; k < 3; ++k) ++edges[std::minmax(t[k], t[(k + 1) % 3])];
    std::vector<char> rim(m.verts.size(), 0);
    for (const auto& [e, n] : edges) {
        CHECK(n <= 2);
        if (n == 1) rim[static_cast<size_t>(e.first)] = rim[static_cast<size_t>(e.second)] = 1;
    }
    std::vector<std::array<double, 2>> out;
    for (size_t i = 0; i < rim.size(); ++i)
        if (!rim[i]) out.push_back(m.verts[i]);
    return out;
}

// Les traits minces ont des sommets intérieurs sur toute leur longueur, les grandes formes gardent leur réseau
// (mêmes formes et mêmes seuils que les tests de PhotoCraft)
void testPuppetThinShapes()
{
    for (double angle : {0.0, 3.14159265358979 / 8, 3.14159265358979 / 4, 3.14159265358979 / 2}) {
        const double dx = std::cos(angle), dy = std::sin(angle);
        img::Layer stroke;
        for (int y = 20; y <= static_cast<int>(40 + 512 * dy); ++y)
            for (int x = 20; x <= static_cast<int>(40 + 512 * dx); ++x) {
                const double px = x + 0.5 - 30, py = y + 0.5 - 30, t = std::clamp(px * dx + py * dy, 0.0, 512.0);
                if (std::hypot(px - t * dx, py - t * dy) <= 8) stroke.pixels.fillRect({x, y, 1, 1}, {255, 0, 0, 255});
            }
        size_t previous = 0;
        for (img::PuppetDensity d : {img::PuppetDensity::Fewer, img::PuppetDensity::Normal, img::PuppetDensity::More}) {
            const img::PuppetMesh m = img::buildPuppetMesh(stroke, d, 2);
            const auto interior = puppetInterior(m);
            for (int bin = 1; bin < 5; ++bin) {
                int n = 0;
                for (const auto& p : interior) {
                    const double along = (p[0] - 30) * dx + (p[1] - 30) * dy;
                    n += along >= bin * 85 && along < (bin + 1) * 85;
                }
                CHECK(n >= 4);
            }
            double longest = 0;
            for (const auto& t : m.tris)
                for (size_t k = 0; k < 3; ++k) {
                    const auto &a = m.verts[static_cast<size_t>(t[k])], &b = m.verts[static_cast<size_t>(t[(k + 1) % 3])];
                    longest = std::max(longest, std::hypot(a[0] - b[0], a[1] - b[1]));
                }
            CHECK(longest < 40);
            CHECK(interior.size() > previous);
            previous = interior.size();
        }
    }
    // Un grand carré prolongé d'une queue : la queue est resserrée, pas le carré
    img::Layer plain, tailed;
    plain.pixels.fillRect({0, 0, 400, 400}, {255, 0, 0, 255});
    tailed.pixels.fillRect({0, 0, 400, 400}, {255, 0, 0, 255});
    tailed.pixels.fillRect({400, 190, 600, 20}, {255, 0, 0, 255});
    const img::PuppetMesh square = img::buildPuppetMesh(plain, img::PuppetDensity::Normal, 2), tail = img::buildPuppetMesh(tailed, img::PuppetDensity::Normal, 2);
    size_t inTail = 0, inSquare = 0;
    for (const auto& p : puppetInterior(tail)) {
        inTail += p[0] > 750;
        inSquare += p[0] < 300 && p[1] > 50 && p[1] < 350;
    }
    CHECK(inTail >= 40);
    CHECK(inSquare <= 300.0 * 300 / (tail.spacing * tail.spacing * std::sqrt(3.0) / 2) * 1.1);
    CHECK(puppetInterior(square).size() <= 404.0 * 404 / (square.spacing * square.spacing * std::sqrt(3.0) / 2) + 16);
    // Le budget sert tous les traits, sur toute leur longueur, et le maillage est toujours le même
    img::Layer lines;
    for (int y = 0; y < 360; y += 12) lines.pixels.fillRect({0, y, 600, 4}, {255, 0, 0, 255});
    const img::PuppetMesh many = img::buildPuppetMesh(lines, img::PuppetDensity::More, 0);
    const auto pts = puppetInterior(many);
    CHECK(pts.size() > 1000 && pts.size() <= 2048);
    for (int y = 0; y < 360; y += 12)
        for (int x = 0; x < 600; x += 100) {
            int n = 0;
            for (const auto& p : pts) n += p[0] >= x && p[0] < x + 100 && p[1] > y && p[1] < y + 4;
            CHECK(n >= 2);
        }
    CHECK(many.verts == img::buildPuppetMesh(lines, img::PuppetDensity::More, 0).verts);
}

// Filtres dynamiques : appliqués à chaque rendu dans l'ordre, dosés par leurs options de fusion et par le masque
// filtrant, qui suit l'objet ; enregistrés avec leurs réglages (le calcul est rendu par l'interface)
void testPuppetWarp()
{
    // Une barre horizontale opaque de 200 × 40 sur fond transparent
    img::Layer bar;
    bar.pixels.fillRect({100, 180, 200, 40}, {200, 60, 30, 255});
    const auto alphaAt = [](const img::Layer& l, int x, int y) { return l.pixelAt(x, y).a; };
    const img::PuppetMesh mesh = img::buildPuppetMesh(bar, img::PuppetDensity::Normal, 2);
    CHECK(!mesh.tris.empty() && mesh.verts.size() > 20);
    CHECK(std::abs(mesh.spacing - 204.0 / 20) < 1e-9); // 20 pas en travers du plus grand côté, extension comprise
    // Le maillage suit la barre agrandie de l'extension
    for (const auto& v : mesh.verts) CHECK(v[0] > 95 && v[0] < 305 && v[1] > 175 && v[1] < 225);
    const img::PuppetMesh fewer = img::buildPuppetMesh(bar, img::PuppetDensity::Fewer, 2), more = img::buildPuppetMesh(bar, img::PuppetDensity::More, 2);
    CHECK(fewer.verts.size() < mesh.verts.size() && mesh.verts.size() < more.verts.size());
    // Une extension négative plus grande que la barre ne laisse aucun maillage ; le calque reste tel quel
    CHECK(img::buildPuppetMesh(bar, img::PuppetDensity::Normal, -30).tris.empty());

    // Sans épingle déplacée : les pixels ne bougent pas
    img::PuppetWarp w;
    w.pins = {{{110, 200}, {110, 200}}, {{290, 200}, {290, 200}}};
    CHECK(w.isIdentity());
    {
        const img::Layer same = img::puppetWarpedLayer(bar, w, img::Resample::Bilinear);
        for (int x = 100; x < 300; x += 7)
            for (int y = 180; y < 220; y += 5) CHECK(alphaAt(same, x, y) == 255 && same.pixelAt(x, y).r == 200);
        CHECK(alphaAt(same, 95, 200) == 0 && alphaAt(same, 200, 230) == 0);
    }
    // L'épingle de droite descend de 60 px, celle de gauche reste : le bout droit suit, le bout gauche ne bouge pas
    w.pins[1].dst = {290, 260};
    CHECK(!w.isIdentity());
    const img::Layer bent = img::puppetWarpedLayer(bar, w, img::Resample::Bilinear);
    CHECK(alphaAt(bent, 290, 260) == 255 && alphaAt(bent, 290, 200) == 0);
    CHECK(alphaAt(bent, 110, 200) == 255 && alphaAt(bent, 110, 170) == 0);
    // Le milieu passe entre les deux, sans déchirure
    CHECK(alphaAt(bent, 200, 230) == 255);
    // Rigide, Normal, Distorsion : trois formes différentes, toutes passant par les épingles
    for (img::PuppetMode m : {img::PuppetMode::Rigid, img::PuppetMode::Distort}) {
        img::PuppetWarp v = w;
        v.mode = m;
        const img::Layer other = img::puppetWarpedLayer(bar, v, img::Resample::Bilinear);
        CHECK(alphaAt(other, 290, 260) == 255 && alphaAt(other, 110, 200) == 255);
        int differ = 0;
        for (int y = 150; y < 300; ++y)
            for (int x = 90; x < 320; ++x) differ += std::abs(int(other.pixelAt(x, y).a) - int(bent.pixelAt(x, y).a)) > 64;
        CHECK(differ > 20);
    }

    // Une seule épingle, à rotation fixe de 90° : la barre tourne autour d'elle et devient verticale
    img::PuppetWarp turn;
    turn.pins = {{{200, 200}, {200, 200}, 90.0}};
    CHECK(!turn.isIdentity());
    const img::Layer turned = img::puppetWarpedLayer(bar, turn, img::Resample::Bilinear);
    CHECK(alphaAt(turned, 200, 280) == 255 && alphaAt(turned, 200, 120) == 255);
    CHECK(alphaAt(turned, 280, 200) == 0 && alphaAt(turned, 120, 200) == 0);

    // Deux morceaux : celui qui n'a pas d'épingle reste en place
    img::Layer two = bar;
    two.pixels.fillRect({100, 300, 40, 40}, {10, 200, 10, 255});
    img::PuppetWarp moveBar;
    moveBar.pins = {{{110, 200}, {110, 200}}, {{290, 200}, {290, 140}}};
    const img::Layer movedTwo = img::puppetWarpedLayer(two, moveBar, img::Resample::Bilinear);
    CHECK(alphaAt(movedTwo, 120, 320) == 255 && movedTwo.pixelAt(120, 320).g == 200);
    CHECK(alphaAt(movedTwo, 290, 140) == 255);

    // Profondeur : là où le maillage se replie, les triangles de l'épingle la plus profonde passent devant
    {
        std::vector<std::array<double, 2>> src{{110, 200}, {290, 200}};
        img::PuppetSolver solver(mesh, src, {false, false});
        const auto order = solver.drawOrder({0, 1}, src);
        CHECK(order.size() == mesh.tris.size());
        // Les derniers triangles dessinés sont du côté de l'épingle de profondeur 1 (à droite)
        const auto centroid = [&](int t) {
            double cx = 0;
            for (int i : mesh.tris[static_cast<size_t>(t)]) cx += mesh.verts[static_cast<size_t>(i)][0] / 3;
            return cx;
        };
        CHECK(centroid(order.back()) > 200 && centroid(order.front()) < 200);
        const auto flat = solver.drawOrder({0, 0}, src);
        CHECK(std::is_sorted(flat.begin(), flat.end()));
    }

    // Le masque de fusion lié suit la déformation : un masque noir sous le bout droit descend avec lui
    {
        img::LayerMask m;
        m.pixels.fillRect({270, 180, 30, 40}, {0, 0, 0, 255});
        std::vector<std::array<double, 2>> src{{110, 200}, {290, 200}}, dst{{110, 200}, {290, 260}};
        img::PuppetSolver solver(mesh, src, {false, false});
        const auto deformed = solver.solve(dst, {std::nullopt, std::nullopt}, img::PuppetMode::Normal, img::kPuppetIterations);
        img::puppetWarpLayerMask(m, solver.mesh(), deformed, solver.drawOrder({0, 0}, src), img::Resample::Bilinear);
        CHECK(m.value(290, 260) < 20);  // le noir est arrivé
        CHECK(m.value(285, 195) > 235); // la place quittée redevient blanche
        CHECK(m.value(50, 50) == 255);  // hors du maillage, rien ne change
        // En 16 bits, un gris fin reste le même gris une fois déplacé
        img::LayerMask fine;
        img::writeCoverage(fine.pixels, img::SampleType::U16, {240, 160, 80, 80}, std::vector<float>(6400, 12345 / 65535.f).data());
        img::puppetWarpLayerMask(fine, solver.mesh(), deformed, solver.drawOrder({0, 0}, src), img::Resample::Bilinear);
        float v = 0;
        img::readMaskRow(fine, 285, 258, 1, &v);
        CHECK(std::abs(v - 12345 / 65535.f) < 3.f / 65535);
    }
}

void testPerspectiveWarp()
{
    using img::PerspectivePlane;
    const img::Quad left{{{0, 0}, {100, 0}, {100, 100}, {0, 100}}}, right{{{100.3, 0}, {200, 0}, {200, 100}, {100.2, 100}}};
    // Deux plans qui partagent une arête : leurs coins à moins d'un demi-pixel sont liés
    std::vector<PerspectivePlane> planes{PerspectivePlane::identity(left), PerspectivePlane::identity(right)};
    const auto groups = img::linkedCorners(planes);
    CHECK(groups.size() == 6);
    CHECK(img::perspectiveIdentity(planes));
    // Rien n'a bougé : l'identité, dedans comme dehors
    {
        const auto m = img::PerspectiveMap::make(planes);
        CHECK(m.has_value());
        for (const auto& [x, y] : {std::pair{10.0, 20.0}, std::pair{150.0, 50.0}, std::pair{-30.0, 120.0}}) {
            const auto [mx, my] = m->map(x, y);
            CHECK(std::abs(mx - x) < 1e-6 && std::abs(my - y) < 1e-6);
        }
    }
    // Un plan seul : exactement l'homographie de ses coins
    {
        PerspectivePlane p = PerspectivePlane::identity(left);
        p.dst = {{{10, 0}, {90, 10}, {100, 100}, {0, 90}}};
        const auto m = img::PerspectiveMap::make({p});
        const auto [x0, y0] = m->map(0, 0);
        const auto [x2, y2] = m->map(100, 100);
        CHECK(std::abs(x0 - 10) < 1e-6 && std::abs(y0) < 1e-6 && std::abs(x2 - 100) < 1e-6 && std::abs(y2 - 100) < 1e-6);
    }
    // Deux plans : le coin partagé bouge, les deux plans le suivent ; l'arête commune reste continue
    {
        std::vector<PerspectivePlane> two = planes;
        two[0].dst[1] = {110, -10};
        img::unifyPlanes(two);
        CHECK(two[1].dst[0] == two[0].dst[1]); // coin lié : une seule arrivée
        const auto m = img::PerspectiveMap::make(two);
        for (double t : {0.1, 0.35, 0.6, 0.9}) {
            const auto a = m->map(100 - 1e-7, 100 * t), b = m->map(100.25 + 1e-7, 100 * t);
            CHECK(std::hypot(a.first - b.first, a.second - b.second) < 0.6);
        }
    }
    // Redresser : une arête d'arrivée presque horizontale devient horizontale, une presque verticale devient verticale
    {
        PerspectivePlane p = PerspectivePlane::identity(left);
        p.dst = {{{0, 0}, {100, 8}, {104, 100}, {0, 96}}};
        std::vector<PerspectivePlane> h{p}, v{p}, both{p};
        img::straightenPlanes(h, img::Straighten::Horizontal);
        CHECK(h[0].dst[0][1] == h[0].dst[1][1] && h[0].dst[2][1] == h[0].dst[3][1] && h[0].dst[1][0] != h[0].dst[2][0]);
        img::straightenPlanes(v, img::Straighten::Vertical);
        CHECK(v[0].dst[1][0] == v[0].dst[2][0] && v[0].dst[0][1] != v[0].dst[1][1]);
        img::straightenPlanes(both, img::Straighten::Auto);
        CHECK(both[0].dst[0][1] == both[0].dst[1][1] && both[0].dst[1][0] == both[0].dst[2][0]);
    }
    // Un quadrilatère dégénéré : pas d'application
    CHECK(!img::PerspectiveMap::make({PerspectivePlane::identity({{{0, 0}, {0, 0}, {0, 0}, {0, 0}}})}).has_value());
    CHECK(!img::PerspectiveMap::make({}).has_value());

    // Les pixels suivent ; le masque lié aussi
    img::Layer l;
    l.pixels.fillRect({20, 20, 60, 60}, {10, 120, 230, 255});
    PerspectivePlane p = PerspectivePlane::identity(left);
    p.dst = {{{30, 0}, {130, 0}, {130, 100}, {30, 100}}}; // tout glisse de 30 px vers la droite
    const auto m = img::PerspectiveMap::make({p});
    const img::Layer moved = img::perspectiveWarpedLayer(l, *m, img::Resample::Bilinear);
    CHECK(moved.pixelAt(25, 50).a == 0 && moved.pixelAt(55, 50).a == 255 && moved.pixelAt(105, 50).a == 255 && moved.pixelAt(112, 50).a == 0);
    img::LayerMask mask;
    mask.pixels.fillRect({20, 20, 10, 10}, {0, 0, 0, 255});
    img::perspectiveWarpLayerMask(mask, *m, img::Resample::Bilinear);
    CHECK(mask.value(55, 25) == 0 && mask.value(25, 25) == 255);
}

void testFilterGallery()
{
    namespace g = img::gallery;
    // Les 47 filtres de Photoshop, six dossiers, dans l'ordre de la galerie
    CHECK(g::filters().size() == 47);
    CHECK(g::filters().front().key == "coloredPencil" && g::filters().back().key == "texturizer");
    int perCategory[6] = {};
    for (const g::Filter& f : g::filters()) ++perCategory[f.category];
    CHECK(perCategory[0] == 15 && perCategory[1] == 8 && perCategory[2] == 3 && perCategory[3] == 14 && perCategory[4] == 1 && perCategory[5] == 6);
    // Valeurs par défaut et bornes
    g::Effect pencil = g::makeEffect(g::find("coloredPencil"));
    CHECK(pencil.get("pencilWidth") == 4 && pencil.get("strokePressure") == 8 && pencil.get("paperBrightness") == 25);
    pencil.set("pencilWidth", 99);
    CHECK(pencil.get("pencilWidth") == 24);
    g::Effect pastels = g::makeEffect(g::find("roughPastels"));
    CHECK(pastels.choice("texture") == "canvas" && pastels.choice("light") == "bottom" && !pastels.flag("invert"));
    pastels.set("texture", 2);
    CHECK(pastels.choice("texture") == "burlap");

    // Une image : dégradé et disque, pour que chaque filtre ait de quoi travailler
    const int w = 64, h = 48;
    img::FloatImage src(static_cast<size_t>(w * h * 4));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float* p = &src[static_cast<size_t>((y * w + x) * 4)];
            const bool disc = (x - 30) * (x - 30) + (y - 24) * (y - 24) < 150;
            p[0] = disc ? 0.9f : x / 63.0f;
            p[1] = disc ? 0.2f : y / 47.0f;
            p[2] = disc ? 0.1f : 0.5f;
            p[3] = x < 4 ? 0.5f : 1.0f;
        }
    const img::Rect bounds{0, 0, w, h};
    for (size_t f = 0; f < g::filters().size(); ++f) {
        img::FloatImage px = src;
        g::apply({g::makeEffect(static_cast<int>(f))}, px, w, h, 0, 0, bounds);
        bool changed = false, finite = true, alphaKept = true;
        for (size_t i = 0; i < px.size(); ++i) {
            finite &= std::isfinite(px[i]) && px[i] >= 0 && px[i] <= 1;
            if (i % 4 == 3) alphaKept &= px[i] == src[i];
            else changed |= std::abs(px[i] - src[i]) > 1e-3f;
        }
        if (!changed || !finite || !alphaKept) std::fprintf(stderr, "  galerie : %s\n", g::filters()[f].key.c_str());
        CHECK(changed && finite && alphaKept);
    }
    // Un calque d'effet masqué ne fait rien ; deux effets s'appliquent l'un après l'autre
    {
        img::FloatImage px = src;
        g::Effect hidden = g::makeEffect(g::find("stamp"));
        hidden.visible = false;
        g::apply({hidden}, px, w, h, 0, 0, bounds);
        CHECK(px == src);
        // Dans l'ordre : Tampon en dernier ne laisse que l'encre et le papier ; en premier, le grain s'y ajoute
        img::FloatImage a = src, b = src;
        g::apply({g::makeEffect(g::find("filmGrain")), g::makeEffect(g::find("stamp"))}, a, w, h, 0, 0, bounds);
        g::apply({g::makeEffect(g::find("stamp")), g::makeEffect(g::find("filmGrain"))}, b, w, h, 0, 0, bounds);
        const auto inkOrPaper = [](const img::FloatImage& im) {
            for (size_t i = 0; i < im.size(); i += 4)
                if (!(im[i] == im[i + 1] && im[i + 1] == im[i + 2] && (im[i] == 0 || im[i] == 1))) return false;
            return true;
        };
        CHECK(inkOrPaper(a) && !inkOrPaper(b));
    }
    // Tampon : seulement l'encre (premier plan) et le papier (arrière-plan)
    {
        img::FloatImage px = src;
        g::Effect stamp = g::makeEffect(g::find("stamp"));
        stamp.foreground = {1, 0, 0};
        stamp.background = {0, 0, 1};
        g::apply({stamp}, px, w, h, 0, 0, bounds);
        bool twoColours = true;
        for (size_t i = 0; i < px.size(); i += 4)
            twoColours &= (px[i] == 1 && px[i + 1] == 0 && px[i + 2] == 0) || (px[i] == 0 && px[i + 1] == 0 && px[i + 2] == 1);
        CHECK(twoColours);
    }
    // Le résultat dépend de la position dans le document, pas de la fenêtre calculée : une partie, avec sa portée
    // autour, donne les mêmes pixels que l'image entière
    {
        const std::vector<g::Effect> stack{g::makeEffect(g::find("spatter")), g::makeEffect(g::find("craquelure"))};
        const int r = g::reach(stack);
        CHECK(r > 0 && r < 40);
        img::FloatImage whole = src;
        g::apply(stack, whole, w, h, 0, 0, bounds);
        const int px0 = 20, py0 = 10, pw = 20, ph = 16;
        const int cx0 = std::max(0, px0 - r), cy0 = std::max(0, py0 - r), cx1 = std::min(w, px0 + pw + r), cy1 = std::min(h, py0 + ph + r);
        const int cw = cx1 - cx0, ch = cy1 - cy0;
        img::FloatImage part(static_cast<size_t>(cw * ch * 4));
        for (int y = 0; y < ch; ++y)
            std::copy_n(&src[static_cast<size_t>(((cy0 + y) * w + cx0) * 4)], cw * 4, &part[static_cast<size_t>(y * cw * 4)]);
        g::apply(stack, part, cw, ch, cx0, cy0, bounds);
        float worst = 0;
        for (int y = py0; y < py0 + ph; ++y)
            for (int x = px0; x < px0 + pw; ++x)
                for (int c = 0; c < 3; ++c)
                    worst = std::max(worst, std::abs(whole[static_cast<size_t>((y * w + x) * 4 + c)] - part[static_cast<size_t>(((y - cy0) * cw + x - cx0) * 4 + c)]));
        CHECK(worst < 1e-4f);
        // Découpage lit toute l'image
        CHECK(g::reach({g::makeEffect(g::find("cutout"))}) >= 1 << 20);
    }
    // Découpage : un carré de 6 pixels reste à Simplicité 0 et se fond dans le fond à 10 ; le fond prend sa couleur
    // moyenne
    {
        const int s = 32;
        img::FloatImage px(static_cast<size_t>(s * s * 4));
        for (int i = 0; i < s * s; ++i) {
            const int x = i % s, y = i / s;
            const bool square = x >= 11 && x < 17 && y >= 11 && y < 17;
            const float v = square ? 0.9f : 0.2f + ((x * 7 + y * 13) % 5) * 0.01f;
            for (int c = 0; c < 3; ++c) px[static_cast<size_t>(i * 4 + c)] = v;
            px[static_cast<size_t>(i * 4 + 3)] = 1;
        }
        const auto cut = [&](float simplicity) {
            img::FloatImage out = px;
            g::Effect e = g::makeEffect(g::find("cutout"));
            e.set("numberOfLevels", 6);
            e.set("edgeSimplicity", simplicity);
            g::apply({e}, out, s, s, 0, 0, {0, 0, s, s});
            return out;
        };
        const img::FloatImage kept = cut(0), merged = cut(10);
        CHECK(kept[static_cast<size_t>((14 * s + 14) * 4)] > 0.8f);
        CHECK(merged[static_cast<size_t>((14 * s + 14) * 4)] < 0.4f);
        // Le fond, de tons voisins, devient uni
        CHECK(std::abs(kept[0] - kept[static_cast<size_t>((s * s - 1) * 4)]) < 1e-5f);
    }
    // Texte : la pile revient telle quelle ; un texte abîmé est refusé
    {
        g::Effect a = g::makeEffect(g::find("neonGlow"));
        a.set("glowSize", -7);
        a.color = {1, 0.5f, 0.25f};
        g::Effect b = g::makeEffect(g::find("grain"));
        b.set("grainType", 3);
        b.visible = false;
        b.foreground = {0.1f, 0.2f, 0.3f};
        std::vector<g::Effect> back;
        CHECK(g::decode(g::encode({a, b}), back) && back.size() == 2);
        CHECK(back[0].filter == a.filter && back[0].get("glowSize") == -7 && back[0].color == a.color);
        CHECK(back[1].choice("grainType") == "clumped" && !back[1].visible && back[1].foreground == b.foreground);
        CHECK(g::decode("", back) && back.empty());
        CHECK(!g::decode("inconnu;x=1", back));
        CHECK(!g::decode("stamp;smoothness=abc", back));
    }
}

// Convertir en objet dynamique : l'opacité et le mode d'un calque seul restent dans le contenu (PhotoCraft #18463)
void testConvertKeepsOpacity()
{
    const auto make = [](uint8_t opacity) {
        Document d(40, 30);
        d.layer(d.addLayer("Fond")).pixels.fillRect({0, 0, 40, 30}, {40, 160, 220, 255});
        const int red = d.addLayer("Rouge");
        d.layer(red).pixels.fillRect({10, 8, 10, 6}, {200, 60, 20, 255});
        d.layer(red).opacity = opacity;
        d.layer(red).blend = BlendMode::Multiply;
        return d;
    };
    const auto at = [](const Document& d, int x, int y) {
        std::array<uint8_t, 4> px{};
        d.composite({x, y, 1, 1}, px.data(), 4);
        return px;
    };
    Document d = make(128);
    const auto before = at(d, 12, 10);
    CHECK(convertToSmartObject(d, "Calque 0", true));
    const Layer& so = d.layer(1);
    CHECK(so.smart && so.opacity == 255 && so.blend == BlendMode::Multiply);
    const Layer& inner = so.smart->contents->layer(0);
    CHECK(inner.opacity == 128 && inner.blend == BlendMode::Multiply);
    const auto after = at(d, 12, 10);
    for (int c = 0; c < 4; ++c) CHECK(std::abs(after[c] - before[c]) <= 2);
    // Convertir en calques : le même mode se replie en un calque
    CHECK(convertSmartToLayers(d, 1, false) == 1 && !d.layer(1).group && d.layer(1).opacity == 128 && d.layer(1).blend == BlendMode::Multiply);
    // Un calque à 0 % se convertit et garde ses 0 % dans le contenu
    Document zero = make(0);
    CHECK(convertToSmartObject(zero, "Calque 0", true) && zero.layer(1).opacity == 255 && zero.layer(1).smart->contents->layer(0).opacity == 0);
    // Une composition qui retient une opacité plus haute la garde sur l'objet ; elle suit l'objet
    Document comp = make(128);
    LayerComp c;
    c.id = 1;
    CompLayerState st;
    st.layer = comp.layer(1).uid;
    st.appearance = CompAppearance{BlendMode::Multiply, 255, 255, nullptr};
    c.states.push_back(st);
    comp.comps.list.push_back(c);
    CHECK(convertToSmartObject(comp, "Calque 0", true) && comp.layer(1).opacity == 128 && comp.layer(1).smart->contents->layer(0).opacity == 255);
    CHECK(comp.comps.list[0].states[0].layer == comp.layer(1).uid);
    // Une opacité retenue plus basse est rapportée à celle du contenu : 64 sous 128 donne 128 sur l'objet
    Document lower = make(128);
    st.layer = lower.layer(1).uid;
    st.appearance->opacity = 64;
    c.states = {st};
    lower.comps.list.push_back(c);
    CHECK(convertToSmartObject(lower, "Calque 0", true) && lower.layer(1).opacity == 255 && lower.comps.list[0].states[0].appearance->opacity == 128);
    // Sans la règle du menu (cadres) : l'objet garde l'opacité
    Document frame = make(128);
    CHECK(convertToSmartObject(frame) && frame.layer(1).opacity == 128 && frame.layer(1).smart->contents->layer(0).opacity == 255);
}

// Convertir en calques sans la transformation : le contenu reste à sa taille, centré sur les coins placés (PhotoCraft #18468)
void testConvertToLayersDropsTransform()
{
    const auto make = [] {
        Document d(40, 30);
        const int red = d.addLayer("Rouge");
        d.layer(red).pixels.fillRect({10, 10, 4, 4}, {255, 0, 0, 255});
        CHECK(convertToSmartObject(d));
        return d;
    };
    Document moved = make();
    CHECK(!placementTransforms(moved.layer(0)));
    Document d = make();
    SmartObject sm = *d.layer(0).smart;
    sm.steps.emplace_back(homographyOf(Affine{2, 0, 0, 2, -12, -12})); // double, autour de (12, 12)
    d.layer(0).smart = std::make_shared<const SmartObject>(std::move(sm));
    CHECK(placementTransforms(d.layer(0)));
    Document kept = d;
    CHECK(convertSmartToLayers(kept, 0) == 0 && kept.layer(0).pixelAt(8, 8).a == 255 && kept.layer(0).pixelAt(15, 15).a == 255);
    CHECK(convertSmartToLayers(d, 0, false, nullptr, false) == 0);
    CHECK(d.layer(0).pixelAt(10, 10) == (Rgba8{255, 0, 0, 255}) && d.layer(0).pixelAt(13, 13).a == 255);
    CHECK(d.layer(0).pixelAt(9, 9).a == 0 && d.layer(0).pixelAt(14, 14).a == 0);
}

void testSmartFilters()
{
    Document d(40, 30);
    d.addLayer("Fond");
    const int red = d.addLayer("Rouge");
    d.layer(red).pixels.fillRect({10, 8, 10, 6}, {200, 0, 0, 255});
    CHECK(convertToSmartObject(d));
    Layer& l = d.layer(1);
    const Rgba8 plain = l.pixelAt(12, 10);
    // Négatif : 255 − v sur toute la zone de travail
    const auto invert = [](Plane& p, const Rect& area, const Mask& sel) {
        return applyFilter(p, area, sel, false, [](FloatImage& px, int w, int h, int, int) {
            for (size_t i = 0; i < static_cast<size_t>(w) * h; ++i)
                for (int c = 0; c < 3; ++c) px[i * 4 + c] = 1.f - px[i * 4 + c];
        });
    };
    CHECK(editSmartFilters(l, d.bounds(), [&](SmartObject& sm) {
        SmartFilter f;
        f.command = "filter.test.invert";
        f.name = "Négatif";
        f.values = {"s:1"};
        f.fn = invert;
        sm.filters.push_back(f);
        sm.filterMask = LayerMask(255);
    }));
    CHECK(l.pixelAt(12, 10) == (Rgba8{55, 255, 255, 255}));
    CHECK(l.pixelAt(0, 0).a == 0); // transparent hors de l'objet : le négatif garde l'alpha
    // Options de fusion : 0 % rend l'objet sans filtre ; deux négatifs s'annulent
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filters[0].opacity = 0; });
    CHECK(l.pixelAt(12, 10) == plain);
    editSmartFilters(l, d.bounds(), [&](SmartObject& sm) {
        sm.filters[0].opacity = 255;
        sm.filters.push_back(sm.filters[0]);
    });
    CHECK(l.pixelAt(12, 10) == plain);
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filters[1].visible = false; });
    CHECK(l.pixelAt(12, 10) == (Rgba8{55, 255, 255, 255}));
    // Désactiver les filtres dynamiques
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filtersEnabled = false; });
    CHECK(l.pixelAt(12, 10) == plain);
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filtersEnabled = true; });
    // Masque filtrant : noir à gauche de x = 15, le filtre ne s'applique qu'à droite
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filterMask->pixels.fillRect({0, 0, 15, 30}, {0, 0, 0, 255}); });
    CHECK(l.pixelAt(12, 10) == plain && l.pixelAt(17, 10) == (Rgba8{55, 255, 255, 255}));
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filterMask->enabled = false; });
    CHECK(l.pixelAt(12, 10) == (Rgba8{55, 255, 255, 255}));
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) { sm.filterMask->enabled = true; });
    // Le masque suit un déplacement de l'objet
    d.moveLayerBy(1, 3, 0);
    CHECK(transformSmartObject(l, homographyOf(Affine::translation(0, 0))));
    CHECK(l.smart->filterMask->x == 3);
    CHECK(l.pixelAt(15, 10) == plain && l.pixelAt(20, 10) == (Rgba8{55, 255, 255, 255}));
    // Sans filtre, plus de masque filtrant
    {
        Layer copy = l;
        editSmartFilters(copy, d.bounds(), [](SmartObject& sm) { sm.filters.clear(); });
        CHECK(!copy.smart->filterMask && copy.pixelAt(20, 10).r == 200);
    }

    // Enregistrement : commande, nom, réglages, options, masque ; le calcul vient du résolveur de l'interface
    editSmartFilters(l, d.bounds(), [](SmartObject& sm) {
        sm.filters[0].blend = BlendMode::Multiply;
        sm.filters[0].opacity = 128;
    });
    const Rgba8 rendered = l.pixelAt(20, 10);
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document r;
    std::string err;
    CHECK(decodeDocument(bytes.data(), bytes.size(), r, err));
    const Layer& back = r.layer(1);
    CHECK(back.smart && back.smart->filters.size() == 2 && back.smart->filtersEnabled);
    const SmartFilter& f = back.smart->filters[0];
    CHECK(f.command == "filter.test.invert" && f.name == "Négatif" && f.values == std::vector<std::string>{"s:1"});
    CHECK(f.blend == BlendMode::Multiply && f.opacity == 128 && f.visible && !back.smart->filters[1].visible && !f.fn);
    CHECK(back.smart->filterMask && back.smart->filterMask->x == 3 && back.smart->filterMask->value(5, 5) == 0);
    CHECK(back.pixelAt(20, 10) == rendered); // les pixels enregistrés sont le rendu
    int asked = 0;
    setSmartFilterResolver([&](const SmartFilter& g) -> std::function<Rect(Plane&, const Rect&, const Mask&)> {
        ++asked;
        return g.command == "filter.test.invert" ? std::function<Rect(Plane&, const Rect&, const Mask&)>(invert) : nullptr;
    });
    Layer again = back;
    editSmartFilters(again, r.bounds(), [](SmartObject&) {});
    CHECK(asked > 0 && again.pixelAt(20, 10) == rendered);
    setSmartFilterResolver(nullptr);
    // Un fichier abîmé (mode de fusion inconnu) est refusé
    {
        std::vector<uint8_t> broken = bytes;
        const std::string tag = "LSFI";
        const auto at = std::search(broken.begin(), broken.end(), tag.begin(), tag.end());
        CHECK(at != broken.end());
        // filtre 0 : après l'étiquette et la longueur (12), activé (1), zone (16), nombre (4), commande, nom, réglages
        size_t k = static_cast<size_t>(at - broken.begin()) + 12 + 1 + 16 + 4;
        k += 4 + std::string("filter.test.invert").size();
        k += 4 + std::string("Négatif").size();
        k += 4 + 4 + 3;
        broken[k] = 250;
        Document bad;
        CHECK(!decodeDocument(broken.data(), broken.size(), bad, err));
    }
}

void testSmartObjects()
{
    // Convertir en objet dynamique : même image, contenu recadré sur ce qui est visible
    Document d(40, 30);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 40, 30}, {255, 255, 255, 255});
    const int red = d.addLayer("Rouge");
    d.layer(red).pixels.fillRect({10, 8, 6, 4}, {255, 0, 0, 255});
    d.layer(red).pixels.fillRect({12, 9, 2, 2}, {0, 0, 255, 255});
    d.layer(red).opacity = 200;
    const Rgba8 before = compositeAt(d, 11, 9), inside = compositeAt(d, 12, 9);
    CHECK(convertToSmartObject(d));
    CHECK(d.layerCount() == 2 && d.active() == 1);
    const Layer& so = d.layer(1);
    CHECK(so.smart && so.smart->contents && so.name == "Rouge" && so.opacity == 200);
    CHECK(so.smart->contents->width() == 6 && so.smart->contents->height() == 4);
    CHECK(so.smart->contents->layer(0).opacity == 255); // l'opacité reste sur l'objet
    CHECK(compositeAt(d, 11, 9) == before && compositeAt(d, 12, 9) == inside);
    CHECK(smartTransformIsIdentity(so));

    // Transformations sans perte : agrandi puis réduit, l'objet revient exactement
    const auto original = [&] {
        std::vector<uint8_t> px(40 * 30 * 4);
        d.composite(d.bounds(), px.data(), 40 * 4);
        return px;
    }();
    Layer& l = d.layer(1);
    CHECK(transformSmartObject(l, homographyOf(Affine{3, 0, 0, 3, -20, -16})));
    CHECK(!smartTransformIsIdentity(l));
    CHECK(contentBounds(l).w == 18 && contentBounds(l).h == 12);
    CHECK(transformSmartObject(l, homographyOf(Affine{1.0 / 3, 0, 0, 1.0 / 3, 20.0 / 3, 16.0 / 3})));
    CHECK(smartTransformIsIdentity(l));
    {
        std::vector<uint8_t> px(40 * 30 * 4);
        d.composite(d.bounds(), px.data(), 40 * 4);
        CHECK(px == original);
    }
    // Un déplacement entier du calque (outil Déplacement) suit dans le placement
    d.moveLayerBy(1, 5, 2);
    CHECK(transformSmartObject(l, homographyOf(Affine::translation(1, 1))));
    CHECK(contentBounds(l).x == 16 && contentBounds(l).y == 11);
    // Rotation puis Réinitialiser la transformation : 100 %, centrée au même endroit
    CHECK(transformSmartObject(l, homographyOf(Affine{0, 1, -1, 0, 35, -8})));
    CHECK(resetSmartTransform(l) && smartTransformIsIdentity(l));
    CHECK(contentBounds(l).w == 6 && contentBounds(l).h == 4);

    // Les copies partagent le contenu ; le remplacer change toutes les occurrences
    d.setActive(1);
    const int copy = d.duplicateLayer(1);
    CHECK(copy == 2 && d.layer(copy).smart->contents == d.layer(1).smart->contents);
    Document green(6, 4);
    green.addLayer("Vert");
    green.layer(0).pixels.fillRect({0, 0, 6, 4}, {0, 255, 0, 255});
    CHECK(replaceSmartContents(d, d.layer(1).smart->contentsId, std::make_shared<const Document>(green)) == 2);
    const Rect cb = contentBounds(d.layer(copy));
    CHECK(d.layer(copy).pixelAt(cb.x + 1, cb.y + 1).g == 255 && d.layer(1).pixelAt(cb.x + 1, cb.y + 1).g == 255);

    // Enregistrement : objet, placement et contenu partagé relus
    d.layer(copy).name = "Copie";
    {
        Layer& t = d.layer(copy);
        transformSmartObject(t, homographyOf(Affine{2, 0, 0, 1, -10, 0}));
    }
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.layerCount() == 3 && back.layer(1).smart && back.layer(2).smart);
    CHECK(back.layer(1).smart->contents == back.layer(2).smart->contents);
    CHECK(back.layer(1).smart->contentsId == back.layer(2).smart->contentsId);
    CHECK(back.layer(2).smart->steps.size() == d.layer(copy).smart->steps.size());
    CHECK(back.layer(2).smart->contents->width() == 6);
    {
        Layer t = back.layer(2);
        renderSmartObject(t);
        CHECK(contentBounds(t) == contentBounds(d.layer(copy)));
    }

    // Convertir en calques : le calque revient à sa place, avec les propriétés de l'objet
    Document e(20, 20);
    e.addLayer("Calque 1");
    e.layer(0).pixels.fillRect({4, 4, 3, 3}, {10, 20, 30, 255});
    CHECK(convertToSmartObject(e));
    e.moveLayerBy(0, 2, 1);
    CHECK(e.layer(0).smart && convertSmartToLayers(e, 0) == 0);
    CHECK(!e.layer(0).smart && e.layer(0).name == "Calque 1" && contentBounds(e.layer(0)) == (Rect{6, 5, 3, 3}));
    CHECK(e.layer(0).pixelAt(7, 6).b == 30);

    // Plusieurs calques : un seul objet, et Convertir en calques les remet dans un groupe du nom de l'objet
    Document m(20, 20);
    m.addLayer("A");
    m.layer(0).pixels.fillRect({0, 0, 4, 4}, {255, 0, 0, 255});
    m.addLayer("B");
    m.layer(1).pixels.fillRect({10, 10, 4, 4}, {0, 0, 255, 255});
    m.setActive(1);
    m.setLayerSelected(0, true);
    CHECK(convertToSmartObject(m));
    CHECK(m.layerCount() == 1 && m.layer(0).name == "B" && m.layer(0).smart->contents->layerCount() == 2);
    CHECK(m.layer(0).smart->contents->width() == 14 && m.layer(0).smart->contents->height() == 14);
    // Mode d'empilement : Moyenne des deux calques
    {
        SmartObject sm = *m.layer(0).smart;
        sm.stackMode = StackStat::Maximum;
        m.layer(0).smart = std::make_shared<const SmartObject>(sm);
        renderSmartObject(m.layer(0));
        CHECK(m.layer(0).pixelAt(1, 1).r == 255 && m.layer(0).pixelAt(11, 11).b == 255);
    }
    CHECK(convertSmartToLayers(m, 0) == 2);
    CHECK(m.layerCount() == 3 && m.layer(2).group && m.layer(2).name == "B" && m.layer(0).depth == 1 && m.validTree());

    // Tous les objets choisis en une fois ; le calque simple choisi avec eux reste ; celui du haut devient actif
    Document two(20, 20);
    for (const char* name : {"A", "B", "C"}) {
        two.setActive(two.addLayer(name));
        two.layer(two.active()).pixels.fillRect({2, 2, 4, 4}, {255, 0, 0, 255});
        if (*name != 'B') CHECK(convertToSmartObject(two));
    }
    two.setActive(2);
    two.setLayerSelected(0, true);
    two.setLayerSelected(1, true);
    CHECK(convertSelectedSmartToLayers(two, false));
    CHECK(two.layerCount() == 3 && !two.layer(0).smart && !two.layer(2).smart && two.layer(1).name == "B" && two.active() == 2);
    CHECK(!convertSelectedSmartToLayers(two, false)); // plus aucun objet

    // L'arrière-plan devient « Calque 0 » ; un calque vide n'est pas converti
    Document bg(10, 10);
    bg.addLayer("Arrière-plan");
    bg.layer(0).background = true;
    bg.layer(0).pixels.fillRect({0, 0, 10, 10}, {255, 255, 255, 255});
    CHECK(convertToSmartObject(bg) && bg.layer(0).name == "Calque 0" && !bg.layer(0).background);
    bg.addLayer("Vide");
    CHECK(!convertToSmartObject(bg) && bg.layerCount() == 2);
}

void testArtboards()
{
    // Premier plan de travail sur un document à Arrière-plan : il prend l'Arrière-plan (devenu « Calque 0 »)
    Document d(40, 30);
    d.addLayer("Arrière-plan");
    d.layer(0).background = true;
    d.layer(0).pixels.fillRect({0, 0, 40, 30}, {255, 0, 0, 255});
    const int b = makeArtboard(d, {5, 5, 20, 10}, Artboard{}, "Plan de travail 1", true);
    CHECK(b == 1 && d.layerCount() == 2 && d.layer(b).artboard && d.layer(b).group);
    CHECK(!d.layer(0).background && d.layer(0).depth == 1 && d.layer(0).name == "Calque 0" && artboardOf(d, 0) == b);
    CHECK(d.validTree() && d.width() == 40 && d.height() == 30);
    std::vector<uint8_t> px(4);
    d.composite({10, 10, 1, 1}, px.data(), 4);
    CHECK(px[0] == 255 && px[1] == 0 && px[3] == 255); // dans le plan : son calque
    d.composite({30, 20, 1, 1}, px.data(), 4);
    CHECK(px[3] == 0); // hors du plan : rien
    CHECK(artboardAt(d, 10, 10) == b && artboardAt(d, 30, 20) == -1);
    // Un plan vide au fond noir, à gauche du canevas : tout le document se décale pour le montrer
    Artboard black;
    black.background = Artboard::Background::Black;
    const int c = makeArtboard(d, {-30, 0, 20, 10}, black, nextArtboardName(d, "Plan de travail"), true);
    CHECK(d.layer(c).name == "Plan de travail 2" && d.width() == 70 && d.height() == 30);
    CHECK(d.layer(c).artboard->rect == (Rect{0, 0, 20, 10}) && d.layer(b).artboard->rect == (Rect{35, 5, 20, 10}));
    d.composite({5, 5, 1, 1}, px.data(), 4);
    CHECK(px[0] == 0 && px[3] == 255); // le fond noir
    d.composite({40, 10, 1, 1}, px.data(), 4);
    CHECK(px[0] == 255 && px[3] == 255); // le calque a suivi le décalage
    // Déplacer le plan déplace son contenu et son rectangle
    d.moveLayerBy(b, 5, 0);
    CHECK(d.layer(b).artboard->rect.x == 40);
    // Enregistrement
    const std::vector<uint8_t> bytes = encodeDocument(d);
    Document back(1, 1);
    std::string error;
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.layer(c).artboard && back.layer(c).artboard->background == Artboard::Background::Black && back.layer(b).artboard->rect.x == 40);
}

void testArtboardExport()
{
    // Deux plans qui se chevauchent : A (blanc, 0..40) et B au-dessus (noir, 30..70)
    Document d(100, 50);
    const int a = makeArtboard(d, {0, 0, 40, 40}, Artboard{}, "Plan A", false);
    Artboard black;
    black.background = Artboard::Background::Black;
    const int b = makeArtboard(d, {30, 0, 40, 40}, black, "Plan B", false);
    CHECK(a >= 0 && b > a);
    const auto px = [](const std::vector<uint8_t>& v, int w, int x, int y) { return v[(static_cast<std::size_t>(y) * w + x) * 4]; };
    const auto alphaAt = [](const std::vector<uint8_t>& v, int w, int x, int y) { return v[(static_cast<std::size_t>(y) * w + x) * 4 + 3]; };
    // Contenu de plan de travail uniquement : le plan A reste blanc là où B le chevauche
    std::vector<uint8_t> only = renderArtboard(d, a, false, true);
    CHECK(only.size() == 40u * 40 * 4 && px(only, 40, 35, 5) == 255 && alphaAt(only, 40, 35, 5) == 255);
    // Inclure les zones de chevauchement : le plan B, au-dessus, recouvre A
    std::vector<uint8_t> over = renderArtboard(d, a, true, true);
    CHECK(px(over, 40, 35, 5) == 0 && px(over, 40, 5, 5) == 255);
    // Un plan au-dessous ne recouvre pas : B reste noir partout
    std::vector<uint8_t> bOver = renderArtboard(d, b, true, true);
    CHECK(px(bOver, 40, 2, 5) == 0 && alphaAt(bOver, 40, 2, 5) == 255);
    // Sans l'arrière-plan : le fond blanc disparaît (transparent), le noir reste
    std::vector<uint8_t> clear = renderArtboard(d, a, false, false);
    CHECK(alphaAt(clear, 40, 5, 5) == 0);
    CHECK(alphaAt(renderArtboard(d, b, false, false), 40, 5, 5) == 255);
    // Un plan hors du canevas se rend entier
    const int c = makeArtboard(d, {-30, 60, 20, 10}, Artboard{}, "Plan C", false);
    std::vector<uint8_t> out = renderArtboard(d, c, false, true);
    CHECK(out.size() == 20u * 10 * 4 && px(out, 20, 0, 0) == 255 && px(out, 20, 19, 9) == 255);
    CHECK(renderArtboard(d, 0, false, true).empty() == !d.layer(0).artboard);

    // Noms des fichiers : préfixe sans séparateur, espaces en « - », caractères interdits, doublons
    d.layer(b).name = "plan a";
    d.layer(c).name = "Plan/C";
    const std::vector<std::string> names = artboardFileNames(d, {a, b, c}, "doc", true);
    CHECK(names.size() == 3 && names[0] == "docPlan-A" && names[1] == "docplan-a-2" && names[2] == "docPlan_C");
    CHECK(artboardFileNames(d, {a}, "", false)[0] == "Plan A");

    // PDF d'images : une page par image, JPEG ou ZIP, masque doux
    PdfPage zip;
    zip.width = 2;
    zip.height = 1;
    zip.rgb = {255, 0, 0, 0, 0, 255};
    zip.alpha = {255, 0};
    PdfPage jpeg;
    jpeg.width = 4;
    jpeg.height = 3;
    jpeg.jpeg = "\xFF\xD8 jpeg";
    const std::string pdf = imagePdf({zip, jpeg}, "Été");
    CHECK(pdf.rfind("%PDF-1.4", 0) == 0 && pdf.find("/Count 2") != std::string::npos);
    CHECK(pdf.find("/MediaBox [0 0 2 1]") != std::string::npos && pdf.find("/MediaBox [0 0 4 3]") != std::string::npos);
    CHECK(pdf.find("/FlateDecode") != std::string::npos && pdf.find("/DCTDecode") != std::string::npos);
    CHECK(pdf.find("/SMask") != std::string::npos && pdf.find("/Title <FEFF00C9007400E9>") != std::string::npos);
    CHECK(pdf.find("%%EOF") != std::string::npos);
    CHECK(pdf.find("/Matte [1 1 1]") != std::string::npos);
    // Taille de la page : pixels × 72 / résolution
    zip.dpi = 300;
    CHECK(imagePdf({zip}, "").find("/MediaBox [0 0 0.48 0.24]") != std::string::npos);
    // La table des renvois pointe sur les objets
    const std::size_t xref = std::stoul(pdf.substr(pdf.rfind("startxref\n") + 10));
    CHECK(pdf.compare(xref, 4, "xref") == 0);
    const std::size_t first = std::stoul(pdf.substr(xref + pdf.substr(xref).find(" f \n") + 4, 10));
    CHECK(pdf.compare(first, 8, "1 0 obj\n") == 0);
    // Repères de plan de travail : ceux qui passent dans un plan ; effacer ceux du plan choisi
    Document gd(100, 50);
    const int ga = makeArtboard(gd, {0, 0, 40, 40}, Artboard{}, "Plan A", false);
    makeArtboard(gd, {30, 0, 40, 40}, Artboard{}, "Plan B", false);
    gd.guides = {{true, 10, {}}, {true, 40, {}}, {false, 20, {}}, {true, 90, {}}, {false, 45, {}}};
    CHECK(isArtboardGuide(gd, gd.guides[0]) && !isArtboardGuide(gd, gd.guides[3]) && !isArtboardGuide(gd, gd.guides[4]));
    CHECK(isArtboardGuide(gd, gd.guides[1])); // 40 : bord de A, mais dans B
    const std::vector<Guide> kept = withoutArtboardGuides(gd, ga);
    CHECK(kept.size() == 3 && kept[0].position == 40 && kept[1].position == 90 && kept[2].position == 45);
    CHECK(withoutArtboardGuides(gd, -1).size() == 5);
    PdfPage bad;
    bad.width = 2;
    bad.height = 2;
    CHECK(imagePdf({bad}).empty() && imagePdf({}).empty());
}

// Enregistrer en PDF et relire (règles de PhotoCraft)
void testPdf()
{
    using Kind = PdfPathElement::Kind;
    // Résolution : 8192 px de côté, 64 Mpx par page, 200 Mpx en tout
    CHECK(pdfEffectiveDpi(300, {{612, 792}}) == 300);
    const double less = pdfEffectiveDpi(2400, {{612, 792}});
    CHECK(less < 2400 && less * 792 / 72 <= 8192.5 && pdfEffectiveDpi(300, std::vector<std::pair<double, double>>(40, {612, 792})) < 300);
    CHECK(isPdf(reinterpret_cast<const uint8_t*>("%PDF-1.4"), 8) && !isPdf(reinterpret_cast<const uint8_t*>("%!PS-"), 5));

    PdfSelectionFont font;
    font.add(U"Aé😀");
    CHECK(font.encode(U"éA") == "0201" && !font.encode(U"z"));
    CHECK(font.objects(7)[2].find("<03> <D83DDE00>") != std::string::npos);
    std::u32string many;
    for (char32_t c = 1; c <= 256; ++c) many.push_back(c + 255);
    font.add(many);
    CHECK(!font.encode(U"A"));

    // Deux pages : un carré rouge en vecteurs au milieu d'une page bleue ; une page verte
    const auto page = [](int w, int h, std::array<uint8_t, 3> c) {
        PdfImagePage p;
        p.width = w;
        p.height = h;
        p.dpi = 144;
        for (int i = 0; i < w * h; ++i) p.rgb.insert(p.rgb.end(), c.begin(), c.end());
        return p;
    };
    PdfImagePage one = page(80, 60, {0, 0, 255});
    one.label = "Été";
    PdfPath square;
    square.fill = std::array<double, 3>{1, 0, 0};
    square.elements = {{Kind::Move, {20, 10}}, {Kind::Line, {60, 10}}, {Kind::Line, {60, 50}}, {Kind::Line, {20, 50}}, {Kind::Close, {}}};
    one.vectors.push_back({{square}, {{U"A", {10, 0, 0, 10, 20, 20}, 0}}});
    const std::string pdf = documentPdf({one, page(40, 30, {0, 255, 0})}, "<xmp/>");
    CHECK(pdf.find("/MediaBox [0 0 40.00 30.00]") != std::string::npos && pdf.find("/Count 2") != std::string::npos);
    CHECK(pdf.find("0 << /P <FEFF00C9007400E9> >> 1 << >>") != std::string::npos && pdf.find("<xmp/>") != std::string::npos);
    const std::size_t xref = std::stoul(pdf.substr(pdf.rfind("startxref\n") + 10));
    CHECK(pdf.compare(xref, 4, "xref") == 0);
    PdfImagePage bad = one;
    bad.rgb.pop_back();
    CHECK(documentPdf({}, "").empty() && documentPdf({bad}, "").empty());
    one.vectors[0].paths[0].elements[0].p[0] = std::numeric_limits<double>::quiet_NaN();
    CHECK(documentPdf({one}, "").empty());

    const auto* bytes = reinterpret_cast<const uint8_t*>(pdf.data());
    if (!pdfImportAvailable()) return;
    PdfImportOptions o;
    o.dpi = 144;
    const PdfImportResult r = importPdf(bytes, pdf.size(), o);
    CHECK(r.error.empty() && r.warnings.empty() && r.doc.layerCount() == 4 && r.doc.resolution == 144);
    if (r.doc.layerCount() == 4) {
        CHECK(r.doc.width() == 80 + 80 + 40 && r.doc.height() == 60);
        CHECK(r.doc.layer(1).artboard && r.doc.layer(1).name == "Page 1" && r.doc.layer(3).artboard->rect == (Rect{160, 0, 40, 30}));
        std::vector<uint8_t> px(200 * 60 * 4);
        r.doc.composite(r.doc.bounds(), px.data(), 200 * 4);
        const auto at = [&](int x, int y) { return std::array<int, 4>{px[(y * 200 + x) * 4], px[(y * 200 + x) * 4 + 1], px[(y * 200 + x) * 4 + 2], px[(y * 200 + x) * 4 + 3]}; };
        CHECK((at(40, 30) == std::array<int, 4>{255, 0, 0, 255}) && (at(5, 5) == std::array<int, 4>{0, 0, 255, 255}));
        CHECK((at(170, 10) == std::array<int, 4>{0, 255, 0, 255}) && at(120, 10)[3] == 0);
    }
    // Une page au choix, page absente, annulation, fichier abîmé
    o.firstPage = 2;
    const PdfImportResult second = importPdf(bytes, pdf.size(), o);
    CHECK(second.doc.layerCount() == 2 && second.doc.width() == 40 && second.warnings.size() == 1);
    o.firstPage = 3;
    CHECK(!importPdf(bytes, pdf.size(), o).error.empty());
    o.firstPage = 0;
    CHECK(importPdf(bytes, pdf.size(), o, [](float) { return false; }).cancelled);
    CHECK(!importPdf(reinterpret_cast<const uint8_t*>("%PDF-1.4 rien"), 13, o).error.empty());
}

void testLayerComps()
{
    Document d(100, 50);
    d.addLayer("Fond");
    const int a = d.addLayer("A");
    d.layer(a).pixels.fillRect({10, 10, 10, 10}, {255, 0, 0, 255});
    const int b = d.addLayer("B");
    d.layer(b).pixels.fillRect({50, 10, 10, 10}, {0, 0, 255, 255});
    CHECK(nextLayerCompName(d, "Composition de calques") == "Composition de calques 1");
    const uint32_t c1 = newLayerComp(d, "Un", "", true, true, true);
    CHECK(c1 != 0 && d.comps.lastApplied == c1 && d.comps.list.size() == 1);
    CHECK(nextLayerCompName(d, "Un") == "Un 1");
    // Deuxième disposition : A caché, B déplacé et en Produit
    d.layer(a).visible = false;
    d.moveLayerBy(b, 20, 5);
    d.layer(b).blend = BlendMode::Multiply;
    d.layer(b).opacity = 128;
    const uint32_t c2 = newLayerComp(d, "Deux", "commentaire", true, true, true);
    // Appliquer la première : tout revient
    CHECK(applyLayerComp(d, c1));
    CHECK(d.layer(a).visible && contentBounds(d.layer(b)).x == 50 && d.layer(b).blend == BlendMode::Normal && d.layer(b).opacity == 255);
    CHECK(d.comps.lastApplied == c1 && d.comps.lastState); // dernier état : la disposition « Deux » (pas encore appliquée)
    // Suivante, en boucle
    CHECK(stepLayerComp(d, 1) && d.comps.lastApplied == c2 && !d.layer(a).visible && contentBounds(d.layer(b)).x == 70);
    CHECK(stepLayerComp(d, 1) && d.comps.lastApplied == c1);
    CHECK(stepLayerComp(d, -1) && d.comps.lastApplied == c2);
    // Une composition qui ne retient que la visibilité ne déplace rien
    d.comps.find(c1)->position = false;
    CHECK(applyLayerComp(d, c1) && d.layer(a).visible && contentBounds(d.layer(b)).x == 70);
    // Dernier état du document : celui d'avant l'application, la composition n'est plus appliquée
    d.layer(a).visible = false; // une modification : le dernier état sera repris
    CHECK(applyLayerComp(d, c1) && d.layer(a).visible);
    CHECK(restoreLastDocumentState(d) && !d.layer(a).visible && d.comps.lastApplied == 0);
    // Mettre à jour la position seule
    d.moveLayerBy(b, 5, 0);
    CHECK(updateLayerComp(d, c2, 2));
    const CompLayerState* st = d.comps.find(c2)->state(d.layer(b).uid);
    CHECK(st && st->position && st->position->first == 75 && st->appearance && st->appearance->blend == BlendMode::Multiply);
    // Dupliquer, avertissements, supprimer
    const uint32_t c3 = duplicateLayerComp(d, c2, " copie");
    CHECK(c3 && d.comps.list.size() == 3 && d.comps.list[2].name == "Deux copie");
    const uint64_t uidA = d.layer(a).uid;
    (void)uidA;
    // Enregistrement : les compositions et leurs calques sont relus
    std::string error;
    Document back(1, 1);
    const std::vector<uint8_t> bytes = encodeDocument(d);
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.comps.list.size() == 3 && back.comps.list[1].name == "Deux" && back.comps.list[1].comment == "commentaire");
    CHECK(back.comps.list[0].visibility && !back.comps.list[0].position && back.comps.lastState.has_value());
    const CompLayerState* bs = back.comps.list[1].state(back.layer(b).uid);
    CHECK(bs && bs->position && bs->position->first == 75 && bs->appearance && bs->appearance->opacity == 128 && bs->visible == true);
    CHECK(missingLayers(back, back.comps.list[1]) == 0);
    // Un calque supprimé : avertissement, puis effacé
    d.removeLayer(a);
    CHECK(missingLayers(d, *d.comps.find(c2)) == 1);
    CHECK(clearCompWarnings(d, c2) && missingLayers(d, *d.comps.find(c2)) == 0 && missingLayers(d, *d.comps.find(c3)) == 1);
    CHECK(clearCompWarnings(d, 0) && missingLayers(d, *d.comps.find(c3)) == 0);
    CHECK(deleteLayerComp(d, c2) && d.comps.list.size() == 2 && !deleteLayerComp(d, c2));

    // Noms des fichiers de Compositions de calques vers fichiers
    CHECK(compFileName("doc", 0, "Ma compo", "", "png", true) == "doc_0000_Ma-compo.png");
    CHECK(compFileName("doc", 12, "Ma compo", "un mot", "jpg", false) == "doc_0012_Ma compo_un mot.jpg");
    CHECK(compFileName("doc", -1, "a/b", "  ", "tif", false) == "doc_a_b.tif");
    const std::string longName = compFileName("p", 1, "nom", std::string(400, 'c'), "png", true);
    CHECK(longName.size() == 255 && longName.rfind("p_0001_nom_cc", 0) == 0 && longName.ends_with(".png"));
}

void testTextStyles()
{
    Document d(100, 50);
    d.addLayer("Fond");
    const int t1 = d.addLayer("Titre");
    TextContent a;
    a.text = "Titre";
    a.size = 30;
    a.styles = TextContent::Underline;
    a.align = TextContent::Align::Center;
    d.layer(t1).text = std::make_shared<const TextContent>(a);
    const int t2 = d.addLayer("Corps");
    TextContent b;
    b.text = "Corps";
    d.layer(t2).text = std::make_shared<const TextContent>(b);
    // Créer un style d'après le titre, l'appliquer au corps
    CHECK(nextTextStyleName(d.textStyles, false, "Style de caractère") == "Style de caractère 1");
    CHECK(createTextStyle(d, false, "Grand", a) && !createTextStyle(d, false, "Grand", a));
    CHECK(applyTextStyle(d, false, "Grand", {t2}));
    CHECK(d.layer(t2).text->size == 30 && d.layer(t2).text->has(TextContent::Underline) && d.layer(t2).text->charStyle == "Grand");
    CHECK(d.layer(t2).text->text == "Corps" && d.layer(t2).text->align == TextContent::Align::Left); // le paragraphe ne change pas
    CHECK(!textStyleOverridden(d.textStyles, *d.layer(t2).text, false));
    // Un remplacement : le « + »
    TextContent over = *d.layer(t2).text;
    over.size = 20;
    d.layer(t2).text = std::make_shared<const TextContent>(over);
    CHECK(textStyleOverridden(d.textStyles, *d.layer(t2).text, false));
    // Effacer le remplacement
    CHECK(applyTextStyle(d, false, "Grand", {t2}) && d.layer(t2).text->size == 30);
    // Redéfinir : les calques qui l'utilisent suivent
    over.size = 40;
    CHECK(redefineTextStyle(d, false, "Grand", over) && d.layer(t2).text->size == 40);
    // Options : nouveau nom suivi par les calques
    TextStyle renamed = *findTextStyle(d.textStyles, false, "Grand");
    renamed.name = "Énorme";
    renamed.settings.size = 50;
    CHECK(setTextStyle(d, false, "Grand", renamed) && d.layer(t2).text->charStyle == "Énorme" && d.layer(t2).text->size == 50);
    // Style de paragraphe, et le style de paragraphe de base
    CHECK(createTextStyle(d, true, "Centré", a));
    CHECK(applyTextStyle(d, true, "Centré", {t2}) && d.layer(t2).text->align == TextContent::Align::Center && d.layer(t2).text->size == 50);
    CHECK(!textStyleOverridden(d.textStyles, *d.layer(t2).text, true));
    CHECK(textStyleOverridden(d.textStyles, *d.layer(t1).text, true)); // centré : diffère du style de base
    CHECK(applyTextStyle(d, true, "", {t1}) && d.layer(t1).text->align == TextContent::Align::Left);
    // Enregistrement : styles et associations relus
    std::string error;
    Document back(1, 1);
    const std::vector<uint8_t> bytes = encodeDocument(d);
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, error));
    CHECK(back.textStyles == d.textStyles && back.layer(t2).text->charStyle == "Énorme" && back.layer(t2).text->paraStyle == "Centré");
    // Supprimer : le calque garde ses réglages, sans style
    CHECK(deleteTextStyle(d, false, "Énorme") && d.layer(t2).text->charStyle.empty() && d.layer(t2).text->size == 50);
    CHECK(!deleteTextStyle(d, false, "Énorme"));
}

void testArtboardAndFrameCommands()
{
    // Plan de travail d'après un groupe : à l'étendue de ses calques visibles, en premier niveau
    Document d(100, 50);
    d.addLayer("Fond");
    d.layer(0).pixels.fillRect({0, 0, 100, 50}, {255, 255, 255, 255});
    const int a = d.addLayer("A");
    d.layer(a).pixels.fillRect({10, 10, 20, 10}, {255, 0, 0, 255});
    const int g = d.groupLayers(a, a, "Groupe 1");
    CHECK(g == 2);
    d.layer(g).blend = BlendMode::Multiply;
    CHECK(artboardFromGroup(d, g, Artboard{}) == g);
    CHECK(d.layer(g).artboard && d.layer(g).artboard->rect == (Rect{10, 10, 20, 10}) && d.layer(g).blend == BlendMode::PassThrough);
    CHECK(artboardFromGroup(d, g, Artboard{}) == -1); // déjà un plan
    // Un nouveau plan va à droite du plus à droite, 100 px plus loin
    CHECK(newArtboardRect(d, 30, 40) == (Rect{130, 10, 30, 40}));
    // Plan de travail d'après des calques : taille choisie, centrée sur les calques
    const int inside = d.addLayer("Dans le plan"); // un plan ouvert et actif reçoit le nouveau calque
    CHECK(artboardOf(d, inside) == inside + 1);
    d.removeLayer(inside);
    d.setActive(0);
    const int b = d.addLayer("B");
    d.layer(b).pixels.fillRect({60, 20, 10, 10}, {0, 0, 255, 255});
    const int c = artboardFromLayers(d, "Plan de travail 2", 20, 0, Artboard{});
    CHECK(c >= 0 && d.layer(c).artboard && d.layer(c).artboard->rect == (Rect{55, 20, 20, 10}) && d.layer(c).depth == 0);
    CHECK(artboardOf(d, c - 1) == c && d.validTree());

    // Cadre d'après des calques : un calque devient l'image d'un cadre à son étendue
    Document e(100, 50);
    e.addLayer("Fond");
    const int r = e.addLayer("Rouge");
    e.layer(r).pixels.fillRect({20, 10, 30, 20}, {255, 0, 0, 255});
    const int f = frameFromLayers(e, "Cadre 1", 0, 0);
    CHECK(f >= 0 && e.layer(f).frame && frameContent(e, f) == r && e.layer(r).smart && e.layer(r).name == "Rouge");
    CHECK(e.layer(r).pixelAt(25, 15).r == 255);
    auto cb = e.layer(f).vmask->path.controlBounds();
    CHECK(cb && (*cb)[0] == 20 && (*cb)[2] == 50);
    // Plusieurs calques : réunis en un objet dynamique, image du cadre de taille choisie centrée
    Document m(100, 50);
    m.addLayer("Fond");
    const int p1 = m.addLayer("P1");
    m.layer(p1).pixels.fillRect({0, 0, 10, 10}, {255, 0, 0, 255});
    const int p2 = m.addLayer("P2");
    m.layer(p2).pixels.fillRect({30, 30, 10, 10}, {0, 255, 0, 255});
    m.setLayerSelected(p1, true);
    const int mf = frameFromLayers(m, "Cadre 1", 20, 20);
    CHECK(mf >= 0 && m.layer(mf).frame && m.validTree());
    const int img = frameContent(m, mf);
    CHECK(img >= 0 && m.layer(img).smart && m.layer(img).name == "P2" && m.layer(img).smart->contents->layerCount() == 2);
    cb = m.layer(mf).vmask->path.controlBounds();
    CHECK(cb && (*cb)[0] == 10 && (*cb)[1] == 10 && (*cb)[2] == 30);
    // Convertir en cadre : un calque de forme devient un cadre vide de sa forme, à la taille choisie
    Document s(100, 50);
    s.addLayer("Fond");
    const int sh = s.addLayer("Ellipse 1");
    s.layer(sh).shape = true;
    s.layer(sh).fill = std::make_shared<const FillContent>();
    s.layer(sh).vmask = VectorMask{};
    s.layer(sh).vmask->path = ellipseShape(10, 10, 20, 10);
    CHECK(convertToFrame(s, sh, "Ellipse 1", 40, 0) == sh);
    CHECK(s.layer(sh).frame && s.layer(sh).group && !s.layer(sh).shape && !s.layer(sh).fill && frameContent(s, sh) == -1);
    cb = s.layer(sh).vmask->path.controlBounds();
    CHECK(cb && std::abs((*cb)[0]) < 1e-9 && std::abs((*cb)[2] - 40) < 1e-9 && std::abs((*cb)[1] - 10) < 1e-9);
    CHECK(convertToFrame(s, 0, "x", 0, 0) == -1);
}

// Plans de travail d'après un groupe et d'autres calques, d'après des calques d'un plan, canevas agrandi par canevas
// entiers (documents des tests de PhotoCraft : from_group_selection_tests, from_layers_nested_tests)
static void testArtboardSelectionRules()
{
    {
        // Exporter sous : la réunion des plans dans le canevas ; rien à rogner sans plan ou s'ils couvrent tout
        Document d(100, 50);
        CHECK(artboardArea(d).empty());
        makeArtboard(d, {0, 0, 100, 50}, Artboard{}, "A", false);
        CHECK(artboardArea(d).empty());
        const int b = makeArtboard(d, {200, 10, 80, 60}, Artboard{}, "B", false);
        d.setSize(400, 90);
        CHECK(artboardArea(d) == (Rect{0, 0, 280, 70}));
        d.layer(b).artboard->rect = {350, 10, 80, 60};
        CHECK(artboardArea(d) == (Rect{0, 0, 400, 70}));
    }
    const auto add = [](Document& d, const char* name, Rect r) {
        const int i = d.addLayer(name);
        d.layer(i).pixels.fillRect(r, {255, 0, 0, 255});
        return i;
    };
    const auto names = [](const Document& d, int parent) {
        std::string out;
        for (int k : d.childrenOf(parent)) out += d.layer(k).name + ",";
        return out;
    };
    const auto find = [](const Document& d, const std::string& name) {
        for (int i = 0; i < d.layerCount(); ++i)
            if (d.layer(i).name == name) return i;
        return -1;
    };
    Document d(800, 600);
    d.addLayer("Fond");
    d.layer(0).background = true;
    const int red = add(d, "Red", {100, 100, 200, 150});
    const int blue = add(d, "Blue", {400, 300, 200, 150});
    const int g = d.groupLayers(red, blue, "Groupe");
    d.setActive(g);
    const int green = d.addLayer("Green");
    if (d.depth(green) > 0) d.moveSubtree(green, d.layerCount() - 1, 0);
    d.layer(d.active()).pixels.fillRect({650, 50, 100, 100}, {0, 255, 0, 255});
    d.setActive(find(d, "Groupe"));
    d.setLayerSelected(find(d, "Green"), true);
    d.setLayerSelected(0, true); // l'Arrière-plan reste dehors
    CHECK(canMakeArtboardFromGroup(d));
    Document hidden = d;
    int b = artboardFromGroup(d, d.active(), Artboard{});
    CHECK(b >= 0 && d.layer(b).artboard->rect == (Rect{100, 50, 650, 400}) && names(d, b) == "Red,Blue,Green," && names(d, -1) == "Fond,Groupe,");
    hidden.layer(find(hidden, "Green")).visible = false;
    b = artboardFromGroup(hidden, hidden.active(), Artboard{});
    CHECK(hidden.layer(b).artboard->rect == (Rect{100, 100, 500, 350}) && names(hidden, b) == "Red,Blue,Green,");
    // Deux groupes : grisé
    Document two(10, 10);
    two.addLayer("a");
    two.addGroup("G1");
    two.setActive(0);
    two.addGroup("G2");
    two.setLayerSelected(find(two, "G1"), true);
    CHECK(!canMakeArtboardFromGroup(two) && canMakeArtboardFromLayers(two));

    // Des calques d'un plan de travail en sortent, dans un nouveau plan au-dessus
    Document e(800, 600);
    e.addLayer("Fond");
    e.layer(0).background = true;
    const int plum = add(e, "Plum", {100, 100, 200, 150});
    e.setActive(plum);
    CHECK(artboardFromLayers(e, "Plan 1", 0, 0, Artboard{}) >= 0);
    e.setActive(find(e, "Plum"));
    const int keep = e.addLayer("Keep");
    CHECK(artboardOf(e, keep) >= 0);
    e.setActive(find(e, "Plan 1"));
    CHECK(!canMakeArtboardFromLayers(e));
    e.layer(e.active()).expanded = false;
    add(e, "Teal", {400, 300, 200, 150});
    add(e, "Gold", {650, 50, 100, 100});
    e.setActive(find(e, "Gold"));
    e.setLayerSelected(find(e, "Plum"), true);
    Document alone = e;
    b = artboardFromLayers(e, "Plan 2", 0, 0, Artboard{});
    CHECK(b >= 0 && e.layer(b).artboard->rect == (Rect{100, 50, 650, 200}) && names(e, b) == "Plum,Gold,");
    CHECK(names(e, -1) == "Fond,Plan 1,Teal,Plan 2," && names(e, find(e, "Plan 1")) == "Keep,");
    // Seul : juste au-dessus du plan qu'il quitte
    alone.setActive(find(alone, "Plum"));
    b = artboardFromLayers(alone, "Plan 2", 0, 0, Artboard{});
    CHECK(names(alone, -1) == "Fond,Plan 1,Plan 2,Teal,Gold," && names(alone, b) == "Plum,");

    // Canevas : un plan à -100, -50 l'agrandit d'un canevas à gauche et en haut
    Document c(800, 600);
    c.addLayer("Fond");
    b = makeArtboard(c, {-100, -50, 300, 200}, Artboard{}, "Plan 1", false, true);
    CHECK(c.width() == 1600 && c.height() == 1200 && c.layer(b).artboard->rect == (Rect{700, 550, 300, 200}));
    Document m(800, 600);
    m.addLayer("Fond");
    CHECK(growCanvasBySteps(m, {{1100, 0, 200, 100}}) == std::pair(0, 0) && m.width() == 1600 && m.height() == 600);

    // Cadre d'après des calques : une taille impaire reste sur les pixels
    Document f(600, 400);
    f.addLayer("Fond");
    add(f, "Red", {50, 50, 100, 80});
    const int fr = frameFromLayers(f, "Cadre 1", 201, 39);
    const auto cb = f.layer(fr).vmask->path.controlBounds();
    CHECK(cb && (*cb)[0] == -1 && (*cb)[1] == 71 && (*cb)[2] == 200 && (*cb)[3] == 110);
}

static void testColor()
{
    // Valeurs de PhotoCraft (crates/color, profils intégrés)
    const auto near = [](float a, float b, float tol) { return std::abs(a - b) <= tol; };
    const auto k = rgbToCmyk({0, 0.25f, 0.25f});
    CHECK(near(k[0], 0.8157391f, 2e-4f) && near(k[1], 0.19014813f, 2e-4f) && near(k[2], 0.3927787f, 2e-4f) && near(k[3], 0.4720323f, 2e-4f));
    const auto c = cmykToRgb({0, 0, 0, 1});
    CHECK(near(c[0], 0.13421722f, 2e-4f) && near(c[1], 0.13264197f, 2e-4f) && near(c[2], 0.12842499f, 2e-4f));
    CHECK((cmykToRgb({0, 0, 0, 0}) == std::array<float, 3>{1, 1, 1}) && (rgbToCmyk({1, 1, 1}) == std::array<float, 4>{0, 0, 0, 0}));
    const auto lab = srgbToLab({0, 0, 1});
    CHECK(near(lab[0], 29.567848f, 1e-3f) && near(lab[1], 68.297226f, 1e-3f) && near(lab[2], -112.02893f, 1e-3f));
    CHECK(IccProfile::builtinIds().size() == 18 && IccProfile::builtin("coated-fogra39")->space() == IccSpace::Cmyk);
    CHECK(!IccProfile::parse(std::vector<uint8_t>(500, 7)));
    const auto srgb = IccProfile::builtin("srgb");
    const auto t = [&](const char* to) { return ColorTransform::make(srgb, IccProfile::builtin(to)); };
    const float in[3] = {0.25f, 0.5f, 0.75f};
    float o[4];
    t("adobe-rgb-compat")->fast(in, o);
    CHECK(near(o[0], 0.34675145f, 2e-4f) && near(o[1], 0.49609464f, 2e-4f) && near(o[2], 0.7361463f, 2e-4f));
    t("dot-gain-20-compat")->fast(in, o);
    CHECK(near(o[0], 0.39077607f, 2e-4f));
    t("lab-d50")->fast(in, o);
    CHECK(near(o[0], 0.5143174f, 2e-4f) && near(o[1], 0.481452f, 2e-4f) && near(o[2], 0.34452996f, 2e-4f));
    t("coated-fogra39")->fast(in, o);
    CHECK(near(o[0], 0.7573862f, 1e-3f) && near(o[1], 0.43108156f, 1e-3f) && near(o[2], 0.026785268f, 1e-3f) && near(o[3], 0.007823006f, 1e-3f));
}

// ---------------------------------------------------------------- Image › Mode, comparé à PhotoCraft
// tests/fixtures/modes.txt : sorties de PhotoCraft (photocraft-engine-core) sur la même petite image. Une ligne de titre
// (nom, mode, bits, profil, nombre de calques), puis les octets en hexadécimal.
struct ModeCase {
    std::vector<std::string> head;
    std::string body;
};
static const std::map<std::string, ModeCase>& modeCases()
{
    static const std::map<std::string, ModeCase> cases = [] {
        std::map<std::string, ModeCase> m;
        std::ifstream in(std::string(IMAGINE_TEST_FIXTURES) + "/modes.txt");
        std::string head, body;
        while (std::getline(in, head) && std::getline(in, body)) {
            ModeCase c;
            std::stringstream s(head);
            for (std::string f; std::getline(s, f, '\t');) c.head.push_back(f);
            c.body = std::move(body);
            const std::string name = c.head[0];
            m[name] = std::move(c);
        }
        return m;
    }();
    return cases;
}
static std::vector<uint8_t> hexBytes(const std::string& s)
{
    const auto digit = [](char c) { return c <= '9' ? c - '0' : c - 'a' + 10; };
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < s.size(); i += 2) out.push_back(static_cast<uint8_t>(digit(s[i]) * 16 + digit(s[i + 1])));
    return out;
}
constexpr int kModeW = 16, kModeH = 12;
static Document modeDocument(const char* profile = nullptr, bool opaque = false)
{
    Document d(kModeW, kModeH);
    d.addLayer("L");
    std::vector<float> px;
    for (int y = 0; y < kModeH; ++y)
        for (int x = 0; x < kModeW; ++x) {
            const int a = x < 3 && y < 4 ? 0 : y == kModeH - 1 && !opaque ? 100 + x * 3 : 255;
            for (const int v : {(x * 17 + y * 3) & 255, (y * 23 + x) & 255, (x * y * 7 + x * 3) & 255, a}) px.push_back(static_cast<float>(v) / 255.f);
        }
    DocumentColor c = d.color;
    writeNative(d.layer(0).pixels, c, d.bounds(), px.data());
    if (profile) assignProfile(d, IccProfile::builtin(profile));
    return d;
}
// Le document est celui que PhotoCraft obtient : mode, profondeur, profil, et pixels à tol près (écart d'un canal, 0 à 1)
static bool sameAsCase(const Document& d, const std::string& name, float tol, bool profile = true)
{
    static const char* const modes[] = {"Bitmap", "Grayscale", "Indexed", "Rgb", "Cmyk", "Lab", "Multichannel", "Duotone"};
    const auto it = modeCases().find(name);
    if (it == modeCases().end()) return std::printf("  %s : absent du fichier\n", name.c_str()), false;
    const ModeCase& c = it->second;
    const PixelFormat f = d.color.format;
    const int bits = sampleBytes(f.sample) * 8;
    const std::string desc = d.color.profile ? d.color.profile->description() : "-";
    // PhotoCraft convertit un document 32 bits dans l'espace de travail tel quel ; imagine, qui garde ses documents 32 bits
    // RVB et gris en lumière linéaire, dans sa variante linéaire : les mêmes couleurs
    const IccProfilePtr curve = name.starts_with("srgb32") && linearLight(f) ? IccProfile::builtin(f.mode == ColorMode::Rgb ? "srgb" : "dot-gain-20-compat") : nullptr;
    if (c.head[1] != modes[static_cast<int>(f.mode)] || c.head[2] != std::to_string(bits) || (profile && c.head[3] != desc && !(curve && desc.starts_with(c.head[3] + " (Linear"))) || c.head[4] != std::to_string(d.layerCount())) {
        std::printf("  %s : %s %d %s %d\n", name.c_str(), modes[static_cast<int>(f.mode)], bits, desc.c_str(), d.layerCount());
        return false;
    }
    const std::vector<uint8_t> want = hexBytes(c.body);
    const int n = f.channels();
    std::vector<float> got(static_cast<size_t>(d.width() * d.height() * n));
    readNative(d.layer(0).pixels, d.color, d.bounds(), got.data());
    if (want.size() != got.size() * static_cast<size_t>(sampleBytes(f.sample))) return std::printf("  %s : taille\n", name.c_str()), false;
    float worst = 0;
    size_t at = 0;
    for (size_t i = 0; i < got.size(); ++i) {
        const size_t alpha = i / static_cast<size_t>(n) * static_cast<size_t>(n) + static_cast<size_t>(n) - 1;
        if (readSample(want.data(), f.sample, static_cast<int>(alpha)) == 0.f && i != alpha) continue;
        float w = readSample(want.data(), f.sample, static_cast<int>(i));
        if (curve && i != alpha) w = curve->decode(0, w);
        const float e = std::abs(got[i] - w) / std::max(1.f, std::abs(w));
        if (e > worst) worst = e, at = i;
    }
    if (worst > tol) std::printf("  %s : écart de %.5f (%.2f/255) au pixel %zu, couche %zu : %g au lieu de %g\n", name.c_str(), worst, worst * 255, at / static_cast<size_t>(n), at % static_cast<size_t>(n), got[at], readSample(want.data(), f.sample, static_cast<int>(at)));
    return worst <= tol;
}
static bool sameTable(const Document& d, const std::string& name)
{
    const ModeCase& c = modeCases().at(name + ".table");
    std::vector<uint8_t> got;
    for (const auto& v : d.color.table->colors) got.insert(got.end(), v.begin(), v.end());
    const bool ok = got == hexBytes(c.body) && c.head[2] == std::to_string(d.color.table->transparent);
    if (!ok) std::printf("  %s : table de %zu couleurs, %s attendues\n", name.c_str(), d.color.table->colors.size(), c.head[1].c_str());
    return ok;
}

static void testColorModes()
{
    CHECK(modeCases().size() > 200);
    const float step = 1.001f / 255;
    const auto depth = [](int bits) { return bits == 8 ? SampleType::U8 : bits == 16 ? SampleType::U16 : SampleType::F32; };
    const std::pair<const char*, ColorMode> modes[] = {{"grayscale", ColorMode::Grayscale}, {"cmyk", ColorMode::Cmyk}, {"lab", ColorMode::Lab}, {"rgb", ColorMode::Rgb}};
    // Niveaux de gris, CMJN, Lab et retour, de 8 à 32 bits
    for (const auto& [tag, src] : {std::pair<std::string, const char*>{"srgb", nullptr}, {"adobe", "adobe-rgb-compat"}})
        for (const int bits : {8, 16, 32})
            for (int m = 0; m < 3; ++m) {
                if (bits == 32 && src) continue;
                Document d = modeDocument(src);
                if (bits != 8) CHECK(convertDepth(d, depth(bits), false, "Fond", "L"));
                CHECK(convertMode(d, modes[m].second, false, "Fond"));
                const std::string name = tag + std::to_string(bits) + "." + modes[m].first;
                const float tol = bits == 8 ? step : 0.004f;
                CHECK(sameAsCase(d, name, tol));
                CHECK(convertMode(d, ColorMode::Rgb, false, "Fond"));
                CHECK(sameAsCase(d, name + ".rgb", tol));
            }
    CHECK(!convertMode(*std::make_unique<Document>(modeDocument()), ColorMode::Rgb, false, ""));
    // Profondeur
    for (const char* p : {"none", "adobe-rgb-compat", "display-p3", "rec2020", "prophoto-compat", "linear-srgb"}) {
        Document d = modeDocument(std::string(p) == "none" ? nullptr : p);
        CHECK(convertDepth(d, SampleType::F32, false, "", ""));
        CHECK(sameAsCase(d, std::string("depth.") + p + ".32", 1e-4f));
        CHECK(convertDepth(d, SampleType::U16, false, "", ""));
        CHECK(sameAsCase(d, std::string("depth.") + p + ".16", 1e-4f));
    }
    {
        Document d = modeDocument();
        convertMode(d, ColorMode::Grayscale, false, "");
        convertDepth(d, SampleType::F32, false, "", "");
        CHECK(sameAsCase(d, "depth.gray.32", step));
        convertDepth(d, SampleType::U8, false, "", "");
        CHECK(sameAsCase(d, "depth.gray.8", step));
    }
    // Attribuer un profil, Convertir en profil
    {
        Document d = modeDocument();
        convertDepth(d, SampleType::F32, false, "", "");
        CHECK(assignProfile(d, IccProfile::builtin("adobe-rgb-compat")));
        CHECK(sameAsCase(d, "assign32", 1e-4f));
        CHECK(!assignProfile(d, IccProfile::builtin("coated-cmyk")));
    }
    for (const auto& [p, dither] : {std::pair<const char*, bool>{"coated-cmyk", true}, {"adobe-rgb-compat", true}, {"dot-gain-20-compat", true}, {"display-p3", false}, {"coated-fogra39", false}})
        for (const auto& [n, intent] : {std::pair<const char*, RenderingIntent>{"relative", RenderingIntent::RelativeColorimetric}, {"perceptual", RenderingIntent::Perceptual}, {"absolute", RenderingIntent::AbsoluteColorimetric}}) {
            Document d = modeDocument();
            CHECK(convertToProfile(d, IccProfile::builtin(p), {intent, intent != RenderingIntent::AbsoluteColorimetric, dither}));
            CHECK(sameAsCase(d, std::string("convert.") + p + "." + n, step));
        }
    // Couleurs indexées : palettes et pixels exacts
    const std::pair<const char*, PaletteKind> palettes[] = {{"selective", PaletteKind::Selective}, {"perceptual", PaletteKind::Perceptual}, {"adaptive", PaletteKind::Adaptive}, {"systemMac", PaletteKind::SystemMac}, {"systemWindows", PaletteKind::SystemWindows}, {"web", PaletteKind::Web}, {"uniform", PaletteKind::Uniform}};
    const std::tuple<const char*, int, ForcedColors, DitherKind> indexed[] = {
        {"256.blackWhite.diffusion", 256, ForcedColors::BlackWhite, DitherKind::Diffusion}, {"16.primaries.pattern", 16, ForcedColors::Primaries, DitherKind::Pattern},
        {"40.none.noise", 40, ForcedColors::None, DitherKind::Noise}, {"8.none.none", 8, ForcedColors::None, DitherKind::None}};
    for (const auto& [pn, pal] : palettes)
        for (const auto& [n, colors, forced, dither] : indexed) {
            Document d = modeDocument(nullptr, true); // opaque : l'image prémultipliée arrondit les couleurs translucides
            IndexedOptions o;
            o.palette = pal, o.colors = colors, o.forced = forced, o.dither = dither, o.transparency = colors != 40;
            CHECK(convertToIndexed(d, o, "Index", "Fond"));
            const std::string name = std::string("indexed.") + pn + "." + n;
            CHECK(sameAsCase(d, name, 0));
            CHECK(sameTable(d, name));
        }
    {
        Document d = modeDocument();
        convertDepth(d, SampleType::U16, false, "", "");
        IndexedOptions o;
        o.colors = 32, o.amount = 1, o.matte = std::array<float, 3>{0x33 / 255.f, 0x66 / 255.f, 0x99 / 255.f};
        CHECK(convertToIndexed(d, o, "Index", "Fond"));
        CHECK(sameAsCase(d, "indexed.matte", 0) && sameTable(d, "indexed.matte"));
        o.palette = PaletteKind::Exact;
        Document e(40, 40);
        e.addLayer("e");
        for (int i = 0; i < 1600; ++i) e.layer(0).pixels.fillRect({i % 40, i / 40, 1, 1}, {uint8_t(i), uint8_t(i / 256), 9, 255});
        std::string why;
        CHECK(!convertToIndexed(e, o, "", "", &why) && e.color == DocumentColor{} && !why.empty());
        // Table des couleurs : les pixels gardent leur entrée, deux entrées devenues égales comprises
        const auto preset = [&](TablePreset p) { ColorTable t = *d.color.table; t.colors = presetTable(p); return t; };
        CHECK(setColorTable(d, preset(TablePreset::BlackBody)) && sameAsCase(d, "table.0.blackBody", 0) && sameTable(d, "table.0.blackBody"));
        CHECK(setColorTable(d, preset(TablePreset::Spectrum)) && sameAsCase(d, "table.1.spectrum", 0) && sameTable(d, "table.1.spectrum"));
        CHECK(setColorTable(d, preset(TablePreset::Grayscale)) && sameAsCase(d, "table.2.grayscale", 0) && sameTable(d, "table.2.grayscale"));
        ColorTable t = *d.color.table;
        t.colors[3] = t.colors[4] = {255, 0, 0};
        CHECK(setColorTable(d, t) && sameAsCase(d, "table.3.custom", 0) && sameTable(d, "table.3.custom"));
        t.colors[3] = {0, 255, 0};
        CHECK(setColorTable(d, t) && sameAsCase(d, "table.4.custom", 0) && sameTable(d, "table.4.custom"));
        CHECK(!setColorTable(d, t));
        t.colors = {{0x10, 0x20, 0x30}, {0x40, 0x50, 0x60}, {0x70, 0x80, 0x90}};
        CHECK(setColorTable(d, t) && sameAsCase(d, "table.short", 0));
        Document two = modeDocument(nullptr, true);
        o = {};
        o.colors = 32;
        CHECK(convertToIndexed(two, o, "Index", "Fond") && two.color.table->transparent == 31);
        t = *two.color.table;
        t.transparent = -1;
        CHECK(setColorTable(two, t) && two.layer(0).pixels.pixel(0, 0).a == 0 && two.layer(0).pixels.pixel(5, 5).a == 255);
    }
    // Bitmap (72 ppp : cellule = 72 / linéature, 2 pixels au moins)
    const std::tuple<const char*, BitmapMethod, float, float, HalftoneShape> screens[] = {
        {"threshold", BitmapMethod::Threshold, 0, 0, HalftoneShape::Round}, {"pattern", BitmapMethod::Pattern, 0, 0, HalftoneShape::Round},
        {"diffusion", BitmapMethod::Diffusion, 0, 0, HalftoneShape::Round}, {"round", BitmapMethod::Halftone, 12, 45, HalftoneShape::Round},
        {"ellipse", BitmapMethod::Halftone, 9, 30, HalftoneShape::Ellipse}, {"line", BitmapMethod::Halftone, 12, -15, HalftoneShape::Line},
        {"square", BitmapMethod::Halftone, 12, 0, HalftoneShape::Square}, {"diamond", BitmapMethod::Halftone, 7, 75, HalftoneShape::Diamond},
        {"cross", BitmapMethod::Halftone, 12, 45, HalftoneShape::Cross}};
    for (const auto& [n, method, freq, angle, shape] : screens) {
        Document d = modeDocument();
        convertMode(d, ColorMode::Grayscale, false, "");
        BitmapScreen s;
        s.method = method, s.angle = angle, s.shape = shape;
        if (freq > 0) s.cell = 72 / freq;
        convertToBitmap(d, s, "Fond");
        CHECK(sameAsCase(d, std::string("bitmap.") + n, 0));
    }
    // Bichromie
    for (int n = 1; n <= 4; ++n)
        for (const auto& [m, mode] : modes) {
            Document d = modeDocument();
            convertMode(d, ColorMode::Grayscale, false, "");
            auto inks = defaultInks(n);
            inks[0].curve = {{0.f, 0.1f}, {0.4f, 0.7f}, {1.f, 0.9f}};
            CHECK(setDuotone(d, inks));
            const std::string name = "duotone." + std::to_string(n) + ".";
            if (mode == ColorMode::Rgb) {
                std::stringstream s(modeCases().at(name + "render").body);
                bool same = true;
                for (int i = 0; i <= 32; ++i)
                    for (const float v : d.color.duotone->render(static_cast<float>(i) / 32)) {
                        float w = 0;
                        s >> w;
                        same &= std::abs(v - w) < 1e-5f;
                    }
                CHECK(same);
            }
            CHECK(convertMode(d, mode, false, ""));
            CHECK(sameAsCase(d, name + m, step));
        }
    // Multicouche
    const InkNames names{"Cyan", "Magenta", "Yellow", "Black", "Alpha"};
    for (const char* from : {"rgb", "cmyk", "lab", "grayscale", "duotone"})
        for (const auto& [back, mode] : modes) {
            Document d = modeDocument();
            for (const auto& [n, m] : modes)
                if (std::string(n) == from) convertMode(d, m, false, "");
            if (std::string(from) == "duotone") convertMode(d, ColorMode::Grayscale, false, ""), setDuotone(d, defaultInks(2));
            convertToMultichannel(d, names, "Fond");
            const std::string name = std::string("multi.") + from;
            if (mode == ColorMode::Rgb) {
                std::string got, inks;
                std::vector<uint8_t> px(static_cast<size_t>(kModeW * kModeH));
                std::stringstream want(modeCases().at(name).body);
                int worst = 0;
                for (const AlphaChannel& a : d.channels) {
                    std::string plane;
                    want >> plane;
                    const auto w = hexBytes(plane);
                    CHECK(w.size() == px.size());
                    for (size_t i = 0; i < px.size(); ++i) px[i] = a.plane.pixelAt(static_cast<int>(i) % kModeW, static_cast<int>(i) / kModeW).r;
                    for (size_t i = 0; i < w.size(); ++i) worst = std::max(worst, std::abs(int(w[i]) - int(px[i])));
                    inks += (inks.empty() ? "" : "|") + a.name;
                    CHECK(a.spot && a.opacity == 0);
                }
                if (worst > 1) std::printf("  %s : %d\n", name.c_str(), worst);
                CHECK(worst <= 1);
                const std::string list = modeCases().at(name + ".names").body;
                size_t at = 0, count = 0;
                for (const AlphaChannel& a : d.channels) {
                    const size_t p = list.find(a.name + ":", at);
                    CHECK(p != std::string::npos);
                    at = p + 1, ++count;
                }
                CHECK(count == static_cast<size_t>(std::count(list.begin(), list.end(), '|')) + 1);
                const auto printed = hexBytes(modeCases().at(name + ".printed").body);
                std::vector<uint8_t> shown(printed.size());
                d.composite(d.bounds(), shown.data(), kModeW * 4);
                worst = 0;
                for (size_t i = 0; i < shown.size(); ++i) worst = std::max(worst, std::abs(int(printed[i]) - int(shown[i])));
                if (worst > 2) std::printf("  %s imprimé : %d\n", name.c_str(), worst);
                CHECK(worst <= 2);
            }
            CHECK(convertMode(d, mode, false, "Fond"));
            CHECK(sameAsCase(d, name + "." + back, (mode == ColorMode::Cmyk ? 4.1f : 1.6f) / 255, false));
        }
}

// Les couleurs portées par les calques suivent la conversion ; les tons directs passent par le fichier
static void testModeLayerColors()
{
    Document d(20, 20);
    d.addLayer("a");
    d.layer(0).pixels.fillRect(d.bounds(), {40, 90, 200, 255});
    auto style = std::make_shared<LayerStyle>(d.layer(0).style ? *d.layer(0).style : LayerStyle{});
    style->items.assign(1, {});
    style->items[0].kind = FxKind::ColorOverlay;
    style->items[0].color = {0, 0.8f, 0};
    d.layer(0).style = style;
    CHECK(convertMode(d, ColorMode::Grayscale, false, ""));
    const std::array<float, 3> c = d.layer(0).style->items[0].color;
    const Rgba8 p = d.layer(0).pixels.pixel(3, 3);
    CHECK(std::abs(c[0] - c[1]) < 1e-3f && std::abs(c[1] - c[2]) < 1e-3f && c[0] > 0.45f && p.r == p.b);
    CHECK(style->items[0].color[1] == 0.8f && style->items[0].color[0] == 0); // l'historique garde l'ancien style
    // Réglages sans équivalent en gris, Vibrance en 32 bits
    Document v(20, 20);
    v.addLayer("a");
    v.layer(0).pixels.fillRect(v.bounds(), {200, 90, 40, 255});
    CHECK(!losesVibrance(v) && !hasColorAdjustments(v));
    // Multicouche : le fichier garde les encres
    Document m = modeDocument();
    convertToMultichannel(m, {"C", "M", "J", "N", "Alpha"}, "Fond");
    CHECK(m.color.format.mode == ColorMode::Multichannel && m.channels.size() == 3 && m.layer(0).background);
    Document back;
    std::string why;
    const auto bytes = encodeDocument(m);
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, why) && back.channels.size() == 3 && back.channels[1].spot && back.channels[1].name == "M" && std::abs(back.channels[1].color[1] - m.channels[1].color[1]) < 0.003f);
    // Engraissement des tons directs : 20 % à 50 %, rien aux extrémités
    CHECK(dotGain(0, 20) == 0 && std::abs(dotGain(1, 20) - 1) < 1e-6f && std::abs(dotGain(0.5f, 20) - 0.7f) < 1e-3f);
}

// Couleur d'outil hors des encres : le pixel posé a les encres de la couleur choisie, pas celles de sa couleur d'écran
static void testSwatchInk()
{
    Document d(20, 20);
    d.color.format.mode = ColorMode::Cmyk;
    d.addLayer("a");
    const Rgba8 want{0, 255, 0, 255}, ink = swatchInDocument(d.color, want);
    float px[5] = {}, got[10] = {};
    nativePixel(d.color, want, px);
    CHECK(swatchInDocument(d.color, ink) == ink);
    const auto half = [](uint8_t v) { return static_cast<uint8_t>((v * 128 + 127) / 255); };
    d.layer(0).pixels.fillRect({0, 0, 1, 1}, ink);
    d.layer(0).pixels.fillRect({1, 0, 1, 1}, {half(ink.r), half(ink.g), half(ink.b), 128}); // bord doux
    settle(d, nullptr);
    readNative(d.layer(0).pixels, d.color, {0, 0, 2, 1}, got);
    for (int i = 0; i < 4; ++i) CHECK(std::abs(got[i] - px[i]) < 0.003f && std::abs(got[5 + i] - px[i]) < 0.003f);
    const Rgba8 put = d.layer(0).pixels.pixel(0, 0);
    CHECK(std::abs(put.r - ink.r) <= 1 && std::abs(put.g - ink.g) <= 1 && std::abs(put.b - ink.b) <= 1);
}

// Couleurs… : jeux nommés, règles à l'ouverture
static void testColorSettings()
{
    ColorSettings& set = colorSettings();
    const ColorSettings was = set;
    CHECK(set == ColorSettings{} && colorPresets().size() == 13);
    for (const std::string& n : colorPresets()) CHECK(colorPreset(set, n).monitor == "auto");
    ColorSettings other = set;
    other.gray = "sgray", other.spotDotGain = 3;
    CHECK(colorPresetOf(other) == "Custom");
    Document d = modeDocument();
    CHECK(!openQuestion(d.color) && !differsFromWorking(d.color));
    d.color.setProfile(IccProfile::builtin("srgb"));
    CHECK(!openQuestion(d.color) && !differsFromWorking(d.color));
    d.color.setProfile(IccProfile::builtin("display-p3"));
    const auto q = openQuestion(d.color);
    CHECK(differsFromWorking(d.color) && q && !q->missing && q->embedded == "Display P3" && q->suggested == OpenAction::Preserve);
    const Rgba8 px = d.layer(0).pixels.pixel(9, 5);
    Document c = d;
    applyOpenPolicy(c);
    CHECK(c.color == d.color);
    resolveOpen(c, OpenAction::Discard);
    CHECK(!c.color.profile && c.layer(0).pixels.pixel(9, 5) == px);
    c = d;
    set.policyRgb = ColorPolicy::Convert;
    CHECK(openQuestion(d.color)->suggested == OpenAction::Convert);
    applyOpenPolicy(c);
    CHECK(sameColors(c.color.profile, IccProfile::builtin("srgb")) && !(c.layer(0).pixels.pixel(9, 5) == px));
    set.askMissing = true, set.askMismatch = false;
    CHECK(!openQuestion(d.color) && openQuestion(DocumentColor{}) && openQuestion(DocumentColor{})->missing);
    set = was;
}

// Affichage géré, formats d'épreuve et couleurs non imprimables : les tables d'affichage de PhotoCraft (5³ couleurs)
static void testDisplayColor()
{
    using K = ProofKind;
    const std::pair<const char*, K> kinds[] = {{"none", K::WorkingCmyk}, {"workingCmyk", K::WorkingCmyk}, {"workingCyanPlate", K::CyanPlate}, {"workingMagentaPlate", K::MagentaPlate}, {"workingYellowPlate", K::YellowPlate}, {"workingBlackPlate", K::BlackPlate}, {"workingCmyPlate", K::CmyPlate}, {"legacyMacintoshRgb", K::LegacyMacRgb}, {"colorBlindnessProtanopia", K::Protanopia}, {"colorBlindnessDeuteranopia", K::Deuteranopia}, {"paper", K::WorkingCmyk}};
    const auto level = [](size_t i) { return static_cast<uint8_t>((i * 255 + 2) / 4); };
    CHECK(!displayFilter({})); // tout en sRVB : rien à faire
    for (const char* doc : {"none.rgb", "adobe-rgb-compat.rgb", "none.grayscale"})
        for (const auto& [n, kind] : kinds) {
            DocumentColor c;
            const bool gray = std::string(doc) == "none.grayscale";
            if (std::string(doc) == "adobe-rgb-compat.rgb") c.setProfile(IccProfile::builtin("adobe-rgb-compat"));
            if (gray) c.format.mode = ColorMode::Grayscale, c.setProfile(IccProfile::builtin("dot-gain-20-compat"));
            ViewColor v;
            v.proof = std::string(n) != "none";
            v.setup.kind = kind;
            v.setup.paper = std::string(n) == "paper";
            const std::string name = std::string("view.") + doc + "." + n;
            const std::string& body = modeCases().at(name).body;
            const DisplayFilter f = displayFilter(c, v);
            if (body == "-") {
                if (f) std::printf("  %s : devrait être vide\n", name.c_str());
                CHECK(!f);
                continue;
            }
            CHECK(static_cast<bool>(f));
            if (!f) continue;
            const auto want = hexBytes(body);
            std::vector<uint8_t> px(want.size()), flagged;
            for (size_t i = 0; i < 125; ++i) px[i * 4] = level(i % 5), px[i * 4 + 1] = level(i / 5 % 5), px[i * 4 + 2] = level(i / 25), px[i * 4 + 3] = 255;
            v.gamutWarning = std::string(n) == "workingCmyk";
            v.gamutColor = {1, 2, 3};
            flagged = px;
            f(px.data(), 125, 1, 125 * 4);
            displayFilter(c, v)(flagged.data(), 125, 1, 125 * 4);
            int worst = 0, wrong = 0;
            size_t at = 0;
            for (size_t i = 0; i < 125; ++i) {
                if (gray && (i % 5 != i / 5 % 5 || i % 5 != i / 25)) continue;
                for (size_t k = 0; k < 3; ++k)
                    if (const int e = std::abs(int(px[i * 4 + k]) - int(want[i * 4 + k])); e > worst) worst = e, at = i;
                if (v.gamutWarning) wrong += (4 * std::abs(flagged[i * 4] - 1) + 4 * std::abs(flagged[i * 4 + 1] - 2) < px[i * 4] + px[i * 4 + 1]) != (want[i * 4 + 3] == 255);
            }
            if (worst > 4 || wrong) std::printf("  %s : %d au point %zu (%d %d %d au lieu de %d %d %d), %d avertissements faux\n", name.c_str(), worst, at, px[at * 4], px[at * 4 + 1], px[at * 4 + 2], want[at * 4], want[at * 4 + 1], want[at * 4 + 2], wrong);
            CHECK(worst <= 4 && wrong <= 1); // 64 et 191 sur 255 : à côté des points de la table
        }
    // Couleurs non imprimables d'une image : les mêmes pixels
    {
        const std::string want = modeCases().at("gamut").body;
        const Document d = modeDocument();
        const auto delta = gamutDelta(d.color, {});
        std::vector<float> px(kModeW * kModeH * 4);
        readNative(d.layer(0).pixels, d.color, d.bounds(), px.data());
        int wrong = 0;
        for (size_t i = 0; i < px.size() / 4; ++i)
            if (px[i * 4 + 3] > 0) wrong += (delta({px[i * 4], px[i * 4 + 1], px[i * 4 + 2]}) > kGamutThreshold) != (want[i * 2] != '0');
        if (wrong) std::printf("  non imprimables : %d faux\n", wrong);
        CHECK(wrong <= 1); // calcul exact ici, par une table de 33³ dans PhotoCraft
    }
    // Pixels prémultipliés : l'alpha reste
    ViewColor v;
    v.proof = true;
    v.setup.kind = K::MagentaPlate;
    uint8_t px[8] = {128, 0, 0, 128, 0, 0, 0, 0};
    displayFilter({}, v)(px, 2, 1, 8);
    CHECK(px[3] == 128 && px[0] < 40 && px[0] == px[1] && px[4] == 0 && px[7] == 0);
    // Couleur de premier plan dans un document gris ou CMJN : celle qu'il peut montrer
    DocumentColor gray;
    gray.format.mode = ColorMode::Grayscale;
    gray.setProfile(IccProfile::builtin("dot-gain-20-compat"));
    const auto s = swatchInDocument(gray, {0, 200, 0, 255});
    CHECK(s.r == 172 && s.g == 172 && s.b == 172 && s.a == 255);
    CHECK(swatchInDocument(gray, {30, 30, 200, 255}).r == 61 && swatchInDocument(gray, {140, 140, 140, 255}).r == 140);
    CHECK(swatchInDocument({}, {0, 200, 0, 255}) == (Rgba8{0, 200, 0, 255}));
    // Deux profils aux mêmes couleurs
    const auto ids = IccProfile::builtinIds();
    std::vector<std::string> order;
    std::stringstream is(modeCases().at("ids").body);
    for (std::string id; is >> id;) order.push_back(id);
    const std::string& same = modeCases().at("same").body;
    int wrong = 0;
    for (size_t i = 0; i < order.size(); ++i)
        for (size_t j = 0; j < order.size(); ++j) wrong += sameColors(IccProfile::builtin(order[i]), IccProfile::builtin(order[j])) != (same[i * order.size() + j] == '1');
    CHECK(order.size() == ids.size() && wrong == 0);
}

// Document 16 bits, CMJN… : valeurs exactes gardées sous l'image 8 bits
static void testNativePixels()
{
    Document d(300, 40);
    d.addLayer("a");
    d.color.format = {ColorMode::Rgb, SampleType::U16};
    std::vector<float> ramp;
    for (int i = 0; i < 300 * 40; ++i) {
        const float v = static_cast<float>(i) / (300 * 40);
        for (const float x : {v, 1 - v, v / 2, 1.f}) ramp.push_back(x);
    }
    writeNative(d.layer(0).pixels, d.color, d.bounds(), ramp.data());
    const auto exact = [&](int x, int y) {
        float px[5];
        readNative(d.layer(0).pixels, d.color, {x, y, 1, 1}, px);
        return std::array<float, 4>{px[0], px[1], px[2], px[3]};
    };
    CHECK(std::abs(exact(7, 3)[0] - 907.f / 12000) < 1e-5f);
    CHECK(d.layer(0).pixels.pixel(7, 3).r == static_cast<uint8_t>(907.f / 12000 * 255 + 0.5f));
    // Une peinture 8 bits ne change que ses pixels
    const std::vector<Layer> before = d.layers();
    const uint8_t red[8] = {255, 0, 0, 255, 255, 0, 0, 255};
    d.layer(0).pixels.writeRect({8, 3, 2, 1}, red, 8);
    CHECK((exact(8, 3) == std::array<float, 4>{1, 0, 0, 1}) && std::abs(exact(7, 3)[0] - 907.f / 12000) < 1e-5f);
    settle(d, &before);
    CHECK((exact(9, 3) == std::array<float, 4>{1, 0, 0, 1}) && std::abs(exact(10, 3)[0] - 910.f / 12000) < 1e-5f);
    CHECK(std::abs(before[0].pixels.tile(0, 0)->at(8, 3)[1] - 235) < 3); // l'état d'avant n'a pas bougé
    // Un calcul qui refait le tampon sans y toucher retrouve les valeurs exactes
    const std::vector<Layer> again = d.layers();
    std::vector<uint8_t> copy(300 * 40 * 4);
    d.layer(0).pixels.readRect(d.bounds(), copy.data(), 1200);
    d.layer(0).pixels = {};
    d.layer(0).pixels.writeRect(d.bounds(), copy.data(), 1200);
    settle(d, &again);
    CHECK(std::abs(exact(11, 3)[0] - 911.f / 12000) < 1e-5f);
    // Fichier
    d.color.setProfile(IccProfile::builtin("display-p3"));
    Document back;
    std::string why;
    const auto bytes = encodeDocument(d);
    CHECK(decodeDocument(bytes.data(), bytes.size(), back, why));
    CHECK(back.color == d.color && back.layer(0).pixels.tile(1, 0)->native && back.layer(0).pixels.tile(1, 0)->native->px == d.layer(0).pixels.tile(1, 0)->native->px);
    // Historique : la profondeur suit les états
    History h;
    h.reset(d, "a");
    const DocumentColor was = d.color;
    DocumentColor cmyk;
    cmyk.format = {ColorMode::Cmyk, SampleType::U8};
    cmyk.setProfile(IccProfile::builtin("coated-cmyk"));
    convertNative(d.layer(0).pixels, d.color, cmyk);
    d.color = cmyk;
    h.push(d, "b");
    h.undo(d);
    CHECK(d.color == was && std::abs(exact(11, 3)[0] - 911.f / 12000) < 1e-5f);
    h.redo(d);
    // Un bleu vif peint dans un document CMJN prend la couleur imprimable
    const uint8_t blue[4] = {0, 0, 255, 255};
    d.layer(0).pixels.writeRect({2, 2, 1, 1}, blue, 4);
    CHECK(!settle(d, nullptr).empty());
    CHECK(d.layer(0).pixels.pixel(2, 2).r > 20 && d.layer(0).pixels.pixel(2, 2).b < 200);
    CHECK(settle(d, nullptr).empty());
    // 32 bits : lumière linéaire, sans borne à 1
    Document f(10, 10);
    f.addLayer("f");
    f.layer(0).pixels.fillRect(f.bounds(), {188, 188, 188, 255});
    DocumentColor deep;
    deep.format = {ColorMode::Rgb, SampleType::F32};
    convertNative(f.layer(0).pixels, f.color, deep);
    float px[4];
    readNative(f.layer(0).pixels, deep, {1, 1, 1, 1}, px);
    CHECK(std::abs(px[0] - 0.5029f) < 1e-3f && f.layer(0).pixels.pixel(1, 1).r == 188);
    const float bright[4] = {4.5f, 1, 0, 1};
    writeNative(f.layer(0).pixels, deep, {1, 1, 1, 1}, bright);
    readNative(f.layer(0).pixels, deep, {1, 1, 1, 1}, px);
    CHECK(px[0] == 4.5f && f.layer(0).pixels.pixel(1, 1).r == 255);
}

// Masques de fusion et couches alpha en 16 et 32 bits : les valeurs fines (hors des niveaux de 1/255) tiennent dans
// l'affichage, les fichiers, la peinture, les déplacements et les conversions
static void testCoverageDepth()
{
    using namespace img;
    constexpr int w = 300, h = 40;
    for (const SampleType sample : {SampleType::U16, SampleType::F32})
        for (const uint8_t outside : {uint8_t{0}, uint8_t{255}}) {
            const float eps = sample == SampleType::U16 ? 1.01f / 65535 : 1e-6f;
            Document d(w, h);
            d.addLayer("a");
            d.layer(0).pixels.fillRect(d.bounds(), {255, 255, 255, 255});
            convertDepth(d, sample, false, "Fond", "Fusion");
            std::vector<float> ramp(static_cast<size_t>(w) * h);
            for (size_t i = 0; i < ramp.size(); ++i) ramp[i] = (static_cast<float>(i) + 0.3f) / static_cast<float>(ramp.size());
            d.layer(0).mask = LayerMask(outside);
            writeCoverage(d.layer(0).mask->pixels, sample, d.bounds(), ramp.data());
            AlphaChannel c;
            c.name = "Alpha 1";
            c.plane = *d.layer(0).mask;
            AlphaChannel ink = c;
            ink.name = "Or";
            ink.spot = true;
            d.channels = {c, ink};
            const auto worst = [&](const LayerMask& m, int dx = 0) {
                float gap = 0;
                std::vector<float> row(w);
                for (int y = 0; y < h; ++y) {
                    readMaskRow(m, dx, y, w, row.data());
                    for (int x = 0; x < w; ++x) gap = std::max(gap, std::abs(row[static_cast<size_t>(x)] - ramp[static_cast<size_t>(y * w + x)]));
                }
                return gap;
            };
            CHECK(worst(*d.layer(0).mask) <= eps);
            // Fusion : l'alpha de l'image suit le masque exact
            std::vector<float> merged(static_cast<size_t>(w) * h * 4);
            d.compositeNative(d.bounds(), merged.data());
            float gap = 0;
            for (size_t i = 0; i < ramp.size(); ++i) gap = std::max(gap, std::abs(merged[i * 4 + 3] - ramp[i]));
            CHECK(gap < 2e-5f);
            // Fichiers .imagine et PSD
            Document back;
            std::string why;
            const auto bytes = encodeDocument(d);
            CHECK(decodeDocument(bytes.data(), bytes.size(), back, why));
            CHECK(back.layer(0).mask && worst(*back.layer(0).mask) <= eps && worst(back.channels[0].plane) <= eps && back.layer(0).mask->outside() == outside);
            const Document psd = openPsd(savePsd(d));
            CHECK(psd.layer(0).mask && worst(*psd.layer(0).mask) <= eps);
            CHECK(psd.channels.size() == 2 && worst(psd.channels[0].plane) <= eps && worst(psd.channels[1].plane) <= eps);
            // Peinture en 8 bits puis settle : les autres pixels gardent leur valeur
            Document p = d;
            const std::vector<Layer> before = p.layers();
            const uint8_t gray[4] = {100, 100, 100, 255};
            p.layer(0).mask->pixels.writeRect({5, 5, 1, 1}, gray, 4);
            p.channels[0].plane.pixels.writeRect({5, 5, 1, 1}, gray, 4);
            settle(p, &before, &d.channels);
            float v[3];
            for (const LayerMask* m : {&*p.layer(0).mask, &p.channels[0].plane}) {
                readMaskRow(*m, 4, 5, 3, v);
                CHECK(std::abs(v[0] - ramp[5 * w + 4]) <= eps && std::abs(v[1] - 100 / 255.f) <= eps && std::abs(v[2] - ramp[5 * w + 6]) <= eps);
            }
            // Un remplissage à 50 % se fait sur les valeurs mêmes
            FillOptions half;
            half.opacity = 0.5f;
            fillColor(*p.layer(0).mask, {0, 10, w, 1}, {255, 255, 255, 255}, {}, half);
            readMaskRow(*p.layer(0).mask, 7, 10, 1, v);
            CHECK(std::abs(v[0] - (ramp[10 * w + 7] + 1) / 2) < 2 * eps + 1e-6f);
            // et un gris moyen posé hors des tuiles ne dérive pas (pas de gamma, pas de lumière linéaire)
            fillColor(*p.layer(0).mask, {600, 0, 8, 8}, {128, 128, 128, 255}, {}, {});
            readMaskRow(*p.layer(0).mask, 607, 3, 2, v);
            CHECK(std::abs(v[0] - 128 / 255.f) <= eps && v[1] == outside / 255.f);
            // Pinceau : le bord d'une tuile absente part de la valeur hors masque
            BrushSettings round;
            round.size = 9;
            round.hardness = 1;
            BrushStroke stroke(*p.layer(0).mask, round, {64, 64, 64, 255}, false, {590, 20, 40, 18});
            stroke.begin(610, 30, 1);
            readMaskRow(*p.layer(0).mask, 610, 30, 1, v);
            CHECK(std::abs(v[0] - 64 / 255.f) < 0.005f);
            readMaskRow(*p.layer(0).mask, 620, 30, 1, v);
            CHECK(v[0] == outside / 255.f);
            // Déplacement par une transformation d'un nombre entier de pixels
            LayerMask moved = *d.layer(0).mask;
            transformMask(moved, Affine::translation(13, 0), Resample::Bicubic);
            CHECK(worst(moved, 13) <= 2 * eps);
            // Retournements
            Document turned = d;
            turnDocument(turned, Turn::FlipHorizontal);
            turnDocument(turned, Turn::FlipHorizontal);
            CHECK(worst(*turned.layer(0).mask) <= eps && worst(turned.channels[0].plane) <= eps);
            // Appliquer le masque : il devient l'alpha ; « D'après la transparence » : l'inverse
            Document applied = d;
            applyLayerMask(applied.layer(0));
            float px[4];
            readNative(applied.layer(0).pixels, applied.color, {50, 20, 1, 1}, px);
            CHECK(!applied.layer(0).mask && std::abs(px[3] - ramp[20 * w + 50]) <= 2 * eps);
            CHECK(worst(maskFromTransparency(applied.layer(0))) <= 3 * eps);
            // D'une profondeur à l'autre
            Document other = d;
            const SampleType to = sample == SampleType::U16 ? SampleType::F32 : SampleType::U16;
            convertDepth(other, to, false, "Fond", "Fusion");
            CHECK(worst(*other.layer(0).mask) <= 1.01f / 65535 && worst(other.channels[0].plane) <= 1.01f / 65535);
            CHECK(other.channels[0].plane.pixels.color() == coverageColor(to));
            convertDepth(other, SampleType::U8, false, "Fond", "Fusion");
            CHECK(worst(*other.layer(0).mask) <= 0.501f / 255 && !other.layer(0).mask->pixels.color() && !other.channels[0].plane.pixels.tile(0, 0)->native);
            // Historique
            History hist;
            hist.reset(d, "a");
            Document e = d;
            convertDepth(e, SampleType::U8, false, "Fond", "Fusion");
            hist.push(e, "b");
            hist.undo(e);
            CHECK(worst(*e.layer(0).mask) <= eps && worst(e.channels[0].plane) <= eps);
            // Image › Appliquer une image et Opérations lisent et écrivent les valeurs mêmes
            CHECK(std::abs(grayPlane(d, 0, kSourceMask, false)[777] - ramp[777]) <= eps);
            LayerMask target(0);
            writeCoverage(target.pixels, sample, d.bounds(), std::vector<float>(ramp.size(), 1.f).data());
            std::vector<std::array<float, 3>> source(ramp.size());
            for (size_t i = 0; i < source.size(); ++i) source[i].fill(ramp[i]);
            applyImage(target, d.bounds(), {}, source, w, ApplyBlend{}, 1, true, nullptr, true);
            CHECK(worst(target) <= eps);
        }
    // Un écart trop faible pour 8 bits n'est pas effacé, ni oublié dans un PSD
    LayerMask faint(255);
    const std::vector<float> nearly(16, 0.9995f);
    writeCoverage(faint.pixels, SampleType::U16, {3, 3, 4, 4}, nearly.data());
    CHECK(!faint.pixels.tiles().empty());
    const std::vector<float> white(16, 1.f);
    writeCoverage(faint.pixels, SampleType::U16, {3, 3, 4, 4}, white.data());
    CHECK(faint.pixels.tiles().empty());
    // TIFF 16 bits : la couche alpha garde ses valeurs, aller et retour
    Document t(20, 10);
    t.addLayer("a");
    t.layer(0).pixels.fillRect(t.bounds(), {10, 20, 30, 255});
    convertDepth(t, SampleType::U16, false, "Fond", "Fusion");
    AlphaChannel a;
    a.name = "Alpha 1";
    const std::vector<float> flat(200, 12345 / 65535.f);
    writeCoverage(a.plane.pixels, SampleType::U16, t.bounds(), flat.data());
    t.channels = {a};
    FileTraits tiff;
    tiff.deep16 = true;
    FlatImage file;
    std::string why;
    CHECK(decodeTiff(encodeTiff(forFile(t, tiff)), file, why) && file.extras.size() == 1 && std::abs(file.extras[0].a[7] - 12345 / 65535.f) < 1e-6f);
    float v = 0;
    readMaskRow(documentFromFlat(file, "Fond", "Calque 0").channels[0].plane, 5, 5, 1, &v);
    CHECK(std::abs(v - 12345 / 65535.f) < 1e-6f);
    // Multicouche et retour : les encres gardent les 16 bits
    Document inks(64, 64);
    inks.addLayer("a");
    convertDepth(inks, SampleType::U16, false, "Fond", "Fusion");
    std::vector<float> rgb(64 * 64 * 4, 1.f);
    for (size_t i = 0; i < 64 * 64; ++i) rgb[i * 4] = rgb[i * 4 + 1] = rgb[i * 4 + 2] = static_cast<float>(i) / 4096.f;
    writeNative(inks.layer(0).pixels, inks.color, inks.bounds(), rgb.data());
    convertToMultichannel(inks, {"Cyan", "Magenta", "Jaune", "Noir", "Alpha"}, "Fond");
    readMaskRow(inks.channels[0].plane, 21, 10, 1, &v);
    CHECK(std::abs(v - (1 - 661 / 4096.f)) < 2e-5f);
    convertMode(inks, ColorMode::Rgb, false, "Fond");
    float px[4];
    readNative(inks.layer(0).pixels, inks.color, {21, 10, 1, 1}, px);
    CHECK(std::abs(px[0] - 661 / 4096.f) < 4e-5f);
}

// compositeNative, compositeChannels, layerNative : les règles du compositeur sur les valeurs exactes
static void testCompositeNative()
{
    const auto at = [](const Document& d, int x = 3, int y = 3) {
        std::array<float, 4> px{};
        d.compositeNative({x, y, 1, 1}, px.data());
        return px;
    };
    Document d = exactDocument({ColorMode::Rgb, SampleType::U16}, {{.5f, .25f, .75f, 1}, {.5003f, .5f, .2f, 1}});
    d.layer(1).blend = BlendMode::Multiply;
    CHECK(near(at(d)[0], .5f * .5003f) && near(at(d)[1], .125f) && near(at(d)[2], .15f) && at(d)[3] == 1);
    d.layer(1).opacity = 51;
    CHECK(near(at(d)[0], .5f + (.5f * .5003f - .5f) * .2f));
    // Masque, écrêtage et calque masqué
    d.layer(1).mask = LayerMask(255);
    d.layer(1).mask->pixels.fillRect({0, 0, 4, 8}, {0, 0, 0, 255});
    CHECK(near(at(d)[0], .5f) && at(d, 6)[0] < .46f);
    d.layer(1).visible = false;
    CHECK(near(at(d, 6)[0], .5f));
    // Hors du document : transparent
    CHECK(at(d, -2)[3] == 0);
    // composite() est cette image arrondie
    uint8_t out[4];
    d.composite({3, 3, 1, 1}, out, 4);
    CHECK(out[0] == 128 && out[1] == 64 && out[2] == 191 && out[3] == 255);
    // 32 bits : sans borne, en lumière linéaire
    d = exactDocument({ColorMode::Rgb, SampleType::F32}, {{2, .25f, 0, 1}, {3, .25f, 0, .5f}});
    CHECK(near(at(d)[0], 2.5f));
    d.layer(1).blend = BlendMode::Add;
    CHECK(near(at(d)[0], 3.5f) && near(at(d)[1], .375f));
    // Réglage : l'exposition dépasse 1 elle aussi, et l'aperçu 32 bits la montre
    Layer adj;
    auto e = std::make_shared<Adjustment>();
    e->kind = Adjustment::Kind::Exposure;
    e->exposure = 1;
    adj.adjustment = e;
    std::vector<Layer> stack = d.layers();
    stack.push_back(adj);
    d.restore(stack, 0);
    CHECK(near(at(d)[0], 7, 1e-3f) && near(at(d)[1], .75f, 1e-3f));
    HdrPreview down;
    down.exposure = -3;
    compositeExposed(d, down, {3, 3, 1, 1}, out, 4);
    CHECK(std::abs(out[0] - linearToSrgb(7.f / 8) * 255) < 1 && std::abs(out[1] - linearToSrgb(.75f / 8) * 255) < 1 && out[3] == 255);
    Pyramid p;
    p.reset(8, 8);
    p.setDisplayFilter({}, [down](const Document& doc, Rect r, uint8_t* o, std::ptrdiff_t stride) { compositeExposed(doc, down, r, o, stride); });
    p.prepare(d, 0, d.bounds());
    CHECK(p.slot(0, 0, 0)->tile->at(3, 3)[0] == out[0]);
    // CMJN : les couches fusionnées mélangent les encres, l'image affichée mélange leurs couleurs (PhotoCraft)
    d = exactDocument({ColorMode::Cmyk, SampleType::U16}, {{.2f, .4f, .6f, .1f, 1}, {.6f, .4f, .2f, .5f, .5f}});
    float ink[5];
    d.compositeChannels({3, 3, 1, 1}, ink, false);
    CHECK(near(ink[0], .4f) && near(ink[3], .3f) && ink[4] == 1);
    const float lower[5] = {.2f, .4f, .6f, .1f, 1}, upper[5] = {.6f, .4f, .2f, .5f, 1};
    const auto c0 = pixelToRgba(d.color.format, lower), c1 = pixelToRgba(d.color.format, upper);
    CHECK(near(at(d)[0], (c0[0] + c1[0]) / 2, 1e-3f) && near(at(d)[2], (c0[2] + c1[2]) / 2, 1e-3f));
    // Gris : R = V = B ; paper : posé sur du blanc
    d = exactDocument({ColorMode::Grayscale, SampleType::U16}, {{.4f, .5f}});
    CHECK(near(at(d)[0], .4f) && at(d)[0] == at(d)[2] && near(at(d)[3], .5f));
    d.compositeChannels({3, 3, 1, 1}, ink, true);
    CHECK(near(ink[0], .7f) && ink[1] == 1);
    // layerNative : le calque et ses masques, sans son opacité
    d.layer(0).opacity = 100;
    d.layer(0).mask = LayerMask(128);
    float own[4];
    d.layerNative(0, {3, 3, 1, 1}, own);
    CHECK(near(own[0], .4f) && near(own[3], .5f * 128 / 255, 1e-4f));
    d.layerNative(0, {3, 3, 1, 1}, own, 0);
    CHECK(near(own[3], .5f));
    // Formules : Addition et Division bornées sauf en 32 bits ; Normal en Lab ; mélange prémultiplié
    const BlendSpace usual = BlendSpace::of({ColorMode::Rgb, SampleType::U16}), open = BlendSpace::of({ColorMode::Rgb, SampleType::F32});
    CHECK(blendExact(BlendMode::Add, {.7f, 0, 0}, {.8f, 0, 0}, usual)[0] == 1 && near(blendExact(BlendMode::Add, {.7f, 0, 0}, {.8f, 0, 0}, open)[0], 1.5f));
    CHECK(near(mixExact({1, 0, 0, 1}, {0, 0, 0, 0}, .5f)[0], 1) && near(mixExact({1, 0, 0, 1}, {0, 0, 0, 0}, .5f)[3], .5f));
    const PxF lum{setLuminosity({.2f, .4f, .6f}, .5f)[0], setLuminosity({.2f, .4f, .6f}, .5f)[1], setLuminosity({.2f, .4f, .6f}, .5f)[2], 1};
    CHECK(near(.3f * lum[0] + .59f * lum[1] + .11f * lum[2], .5f, 1e-4f));
    CHECK(near(compositeExactFill(BlendMode::Normal, {1, 1, 1, 1}, {0, 0, 0, 1}, .5f, .5f, usual)[0], .75f));
    PxF row[2] = {{1, 1, 1, 1}, {0, 0, 0, 0}};
    const PxF src[2] = {{0, 0, 0, .5f}, {.3f, .3f, .3f, 1}};
    compositeRow(row, src, 2, BlendMode::Normal, 1, 1, usual, 0, 0);
    CHECK(near(row[0][0], .5f) && near(row[1][0], .3f) && row[1][3] == 1);
    // Fusion si : hors du RVB 8 bits, la rampe commence au seuil même
    BlendRange r;
    r.black[0] = 100, r.black[1] = 104;
    CHECK(r.weight(100, false) == 0 && near(r.weight(102, false), .5f) && near(r.weight(102), .6f) && r.weight(104, false) == 1);
}

// Les modes de fusion que PhotoCraft refuse selon le format
static void testGreyedModes()
{
    const auto has = [](const std::vector<BlendMode>& v, BlendMode m) { return std::find(v.begin(), v.end(), m) != v.end(); };
    CHECK(greyedModes({}).empty() && greyedLayerModes({}).empty() && greyedGroupModes({}).empty());
    const PixelFormat rgb32{ColorMode::Rgb, SampleType::F32}, gray8{ColorMode::Grayscale, SampleType::U8}, gray16{ColorMode::Grayscale, SampleType::U16};
    CHECK(greyedModes(rgb32).size() == 12 && has(greyedModes(rgb32), BlendMode::Screen) && !has(greyedModes(rgb32), BlendMode::Add));
    CHECK(has(greyedModes(gray8), BlendMode::Hue) && greyedModes(gray16).empty() && greyedLayerModes(gray16).size() == 6 && greyedGroupModes(gray16).empty());
    CHECK(greyedLayerModes({ColorMode::Grayscale, SampleType::F32}).size() == 18 && greyedGroupModes({ColorMode::Grayscale, SampleType::F32}).size() == 18);
    CHECK(has(greyedModes({ColorMode::Lab, SampleType::U8}), BlendMode::Darken) && greyedModes({ColorMode::Lab, SampleType::U16}).empty());
    CHECK(greyedGroupModes({ColorMode::Lab, SampleType::U8}).empty() && greyedGroupModes({ColorMode::Lab, SampleType::U16}).size() == 8);
    CHECK(!has(greyedModes({ColorMode::Indexed, SampleType::U8}), BlendMode::Dissolve) && has(greyedModes({ColorMode::Indexed, SampleType::U8}), BlendMode::Darken));
    CHECK(!has(greyedModes({ColorMode::Bitmap, SampleType::U8}), BlendMode::Lighten) && has(greyedModes({ColorMode::Bitmap, SampleType::U8}), BlendMode::Multiply));
}

// readRgba, writeRgba, mapNativeRows et les réglages sur les valeurs exactes
static void testExactAdjustments()
{
    // Une couleur non touchée garde ses encres, une autre prend celles de sa nouvelle couleur
    Document d = exactDocument({ColorMode::Cmyk, SampleType::U16}, {{.123f, .456f, .3f, .25f, 1}});
    std::vector<float> px(8 * 8 * 4), was;
    readRgba(d.layer(0).pixels, &d.color, d.bounds(), px.data());
    was = px;
    px[0] = px[1] = px[2] = 1;
    writeRgba(d.layer(0).pixels, &d.color, d.bounds(), px.data(), was.data());
    CHECK(near(exactAt(d.layer(0), d.color, 1, 0)[0], .123f) && near(exactAt(d.layer(0), d.color, 0, 0)[1], 0, 1e-3f));
    CHECK(near(documentRgb(&d.color, {.5f, .5f, .5f})[0], .5f));
    DocumentColor real;
    real.format = {ColorMode::Rgb, SampleType::F32};
    CHECK(near(documentRgb(&real, {.5f, 1, 0})[0], srgbToLinear(.5f)));
    mapNativeRows(d.layer(0).pixels, d.color, {0, 0, 8, 4}, [](float* p, int n, int, int) {
        for (int i = 0; i < n; ++i) p[i * 5 + 3] = .9f;
        return true;
    });
    CHECK(near(exactAt(d.layer(0), d.color, 2, 3)[3], .9f) && near(exactAt(d.layer(0), d.color, 2, 4)[3], .25f));
    // Négatif : sur les encres mêmes ; la sélection dose sans arrondi à 8 bits
    Adjustment a;
    a.kind = Adjustment::Kind::Invert;
    d = exactDocument({ColorMode::Cmyk, SampleType::U16}, {{.123f, .456f, .3f, .25f, 1}});
    applyAdjustment(d.layer(0), d.bounds(), a, Mask::rect(8, 8, {0, 0, 4, 8}));
    CHECK(near(exactAt(d.layer(0), d.color, 1, 1)[0], .877f) && near(exactAt(d.layer(0), d.color, 1, 1)[3], .75f) && near(exactAt(d.layer(0), d.color, 6, 1)[0], .123f));
    d = exactDocument({ColorMode::Rgb, SampleType::U16}, {{.5003f, .25f, .1f, .5f}});
    applyAdjustment(d.layer(0), d.bounds(), a, {});
    CHECK(near(exactAt(d.layer(0), d.color, 1, 1)[0], .4997f) && near(exactAt(d.layer(0), d.color, 1, 1)[3], .5f));
    // Niveaux : une rampe de 16 bits garde ses valeurs entre deux niveaux de 8 bits
    a.kind = Adjustment::Kind::Levels;
    a.levelsMaster.gamma = 2;
    d = exactDocument({ColorMode::Rgb, SampleType::U16}, {{.5f, .25f, .1f, 1}});
    const float next[4] = {.5005f, .25f, .1f, 1};
    writeNative(d.layer(0).pixels, d.color, {0, 0, 1, 1}, next);
    applyAdjustment(d.layer(0), d.bounds(), a, {});
    const float step = exactAt(d.layer(0), d.color, 0, 0)[0] - exactAt(d.layer(0), d.color, 1, 1)[0];
    CHECK(step > 1e-4f && step < 1e-3f);
    // 32 bits : Exposition multiplie, sans borne
    a = {};
    a.kind = Adjustment::Kind::Exposure;
    a.exposure = 2;
    d = exactDocument(real.format, {{.5f, 3, 0, 1}});
    applyAdjustment(d.layer(0), d.bounds(), a, {});
    CHECK(near(exactAt(d.layer(0), d.color, 1, 1)[0], 2, 1e-3f) && near(exactAt(d.layer(0), d.color, 1, 1)[1], 12, 1e-2f));
    // mapRgbaArea : le contenu en un tampon, dosé par la sélection
    const Rect done = mapRgbaArea(d.layer(0), d.bounds(), Mask::rect(8, 8, {0, 0, 4, 8}), [](std::vector<std::array<float, 4>>& v, Rect r) {
        CHECK(r.w == 8 && r.h == 8 && v.size() == 64);
        for (auto& p : v) p[0] = 5;
    });
    CHECK(done == d.bounds() && near(exactAt(d.layer(0), d.color, 1, 1)[0], 5) && near(exactAt(d.layer(0), d.color, 6, 1)[0], 2, 1e-3f));
    CHECK(near(shiftColor({.8f, .2f, .2f}, 1, 120, 0, 0)[1], .8f, 1e-4f) && near(shiftColor({.8f, .2f, .2f}, 0, 120, 0, 0)[0], .8f));
    // Accentuation sans borne (32 bits)
    FloatImage edge(8 * 4, 1);
    for (size_t i = 0; i < 4; ++i) edge[i * 4] = 3;
    FloatImage held = edge;
    unsharpMask(edge, 8, 1, 100, 1, 0, true);
    unsharpMask(held, 8, 1, 100, 1, 0);
    CHECK(edge[12] > 3 && held[12] == 1);
}

// Transformations, recadrages, déplacements : mêmes calculs qu'en 8 bits, sur les valeurs exactes
static void testExactGeometry()
{
    const PixelFormat deep{ColorMode::Cmyk, SampleType::U16};
    const std::vector<float> a{.1001f, .2f, .3f, .4f, 1}, b{.5f, .6f, .7f, .8f, 1};
    const auto split = [&] {
        Document d = exactDocument(deep, {a});
        std::vector<float> right;
        for (int i = 0; i < 4 * 8; ++i) right.insert(right.end(), b.begin(), b.end());
        writeNative(d.layer(0).pixels, d.color, {4, 0, 4, 8}, right.data());
        return d;
    };
    Document d = split();
    turnDocument(d, Turn::FlipHorizontal);
    CHECK(near(exactAt(d.layer(0), d.color, 7, 2)[0], .1001f) && near(exactAt(d.layer(0), d.color, 0, 2)[3], .8f));
    d = split();
    turnDocument(d, Turn::Rotate90Cw);
    CHECK(near(exactAt(d.layer(0), d.color, 2, 0)[0], .1001f) && near(exactAt(d.layer(0), d.color, 2, 7)[0], .5f));
    d = split();
    cropDocument(d, {3, 0, 3, 8}, true);
    CHECK(d.width() == 3 && near(exactAt(d.layer(0), d.color, 0, 2)[0], .1001f) && near(exactAt(d.layer(0), d.color, 2, 2)[0], .5f));
    d = split();
    resizeDocument(d, 4, 4, Resample::Bilinear);
    CHECK(near(exactAt(d.layer(0), d.color, 0, 1)[0], .1001f) && near(exactAt(d.layer(0), d.color, 3, 1)[3], .8f));
    // Un déplacement d'un demi-pixel : la moyenne des encres
    d = split();
    const Layer moved = transformedLayer(d.layer(0), Affine::translation(.5, 0), Resample::Bilinear);
    CHECK(near(exactAt(moved, d.color, 4, 3)[0], (.1001f + .5f) / 2) && near(exactAt(moved, d.color, 4, 3)[3], .6f));
    CHECK(freeTransformMethod(d.layer(0).pixels, Resample::Bicubic) == Resample::Bicubic);
    Document real = exactDocument({ColorMode::Rgb, SampleType::F32}, {{4, 0, 0, 1}});
    CHECK(freeTransformMethod(real.layer(0).pixels, Resample::Bicubic) == Resample::Bilinear && freeTransformMethod(real.layer(0).pixels, Resample::Nearest) == Resample::Nearest);
    CHECK(near(exactAt(transformedLayer(real.layer(0), Affine::translation(.25, 0), Resample::Bilinear), real.color, 4, 3)[0], 4, 1e-4f));
    // Décalage en boucle, soulever et reposer, poser par-dessus
    d = split();
    CHECK(wrapPlane(d.layer(0), d.bounds(), 2, 0));
    CHECK(near(exactAt(d.layer(0), d.color, 1, 1)[0], .5f) && near(exactAt(d.layer(0), d.color, 2, 1)[0], .1001f));
    d = split();
    const LiftedPixels lifted = liftSelection(d.layer(0), Mask::rect(8, 8, {0, 0, 2, 8}), true, std::nullopt, d.bounds());
    Plane out = d.layer(0);
    placeLifted(out, lifted, 5, 0);
    CHECK(near(exactAt(out, d.color, 5, 1)[0], .1001f) && near(exactAt(out, d.color, 7, 1)[0], .5f));
    Document top = exactDocument(deep, {{.9f, .6f, .7f, .0f, .5f}});
    compositeOver(d.layer(0), top.layer(0));
    CHECK(near(exactAt(d.layer(0), d.color, 1, 1)[0], (.1001f + .9f) / 2) && near(exactAt(d.layer(0), d.color, 1, 1)[3], .2f));
}

// Remplir, dégradé, effacer, atténuer, gomme magique, pinceau et gomme sur les valeurs exactes
static void testExactPaint()
{
    const PixelFormat deep{ColorMode::Rgb, SampleType::U16}, cmyk{ColorMode::Cmyk, SampleType::U16}, real{ColorMode::Rgb, SampleType::F32};
    Document d = exactDocument(deep, {{.5003f, .25f, .1f, 1}});
    FillOptions o;
    o.opacity = .5f;
    fillColor(d.layer(0), {0, 0, 4, 8}, {255, 0, 0, 255}, {}, o);
    CHECK(near(exactAt(d.layer(0), d.color, 1, 1)[0], (.5003f + 1) / 2) && near(exactAt(d.layer(0), d.color, 1, 1)[1], .125f) && near(exactAt(d.layer(0), d.color, 5, 1)[0], .5003f));
    // La couleur d'un document 32 bits est linéaire
    Document f = exactDocument(real, {{4, 0, 0, 1}});
    fillColor(f.layer(0), {0, 0, 4, 8}, {188, 188, 188, 255}, {}, {});
    CHECK(near(exactAt(f.layer(0), f.color, 1, 1)[1], srgbToLinear(188 / 255.f), 1e-4f) && exactAt(f.layer(0), f.color, 5, 1)[0] == 4);
    // Dégradé 16 bits : plus de 256 valeurs
    Document wide = exactDocument(deep, {{0, 0, 0, 1}}, 1000, 2);
    GradientOptions g;
    g.from = {0, 0, 0, 255}, g.to = {255, 255, 255, 255};
    fillGradient(wide.layer(0), wide.bounds(), {0, 0}, {1000, 0}, g, {});
    std::set<float> steps;
    for (int x = 0; x < 1000; ++x) steps.insert(exactAt(wide.layer(0), wide.color, x, 1)[0]);
    CHECK(steps.size() > 900 && near(exactAt(wide.layer(0), wide.color, 500, 0)[0], .5f, 2e-3f));
    // Effacer garde les encres de ce qui reste ; un alpha de moins d'un niveau n'est pas jeté
    Document c = exactDocument(cmyk, {{.123f, .456f, .3f, .25f, 1}});
    std::vector<uint8_t> half(64, 128);
    clearPixels(c.layer(0), c.bounds(), Mask::fromBytes(8, 8, half.data(), 8), false);
    const auto left = exactAt(c.layer(0), c.color, 1, 1);
    CHECK(near(left[0], .123f) && near(left[3], .25f) && near(left[4], 127 / 255.f, 1e-3f));
    TileBuffer faint;
    const float ghost[5] = {.1f, .1f, .1f, .1f, .001f};
    writeNative(faint, c.color, {0, 0, 1, 1}, ghost);
    faint.setColor(std::make_shared<DocumentColor>(c.color));
    faint.pruneEmpty();
    CHECK(faint.tile(0, 0) && faint.pixel(0, 0).a == 0);
    // Atténuer : moitié avant, moitié après
    Document before = exactDocument(deep, {{.2f, .2f, .2f, 1}}), after = exactDocument(deep, {{.4001f, .2f, .2f, 1}});
    Plane mix = after.layer(0);
    fadePixels(mix, before.layer(0), after.layer(0), 51, BlendMode::Normal);
    CHECK(near(exactAt(mix, before.color, 1, 1)[0], .2f + .2001f * .2f));
    // Gomme magique : la région dosée perd son alpha, ses couleurs restent
    c = exactDocument(cmyk, {{.123f, .456f, .3f, .25f, 1}});
    magicErase(c.layer(0), c.bounds(), Mask::rect(8, 8, {0, 0, 4, 8}), .4f, {}, nullptr);
    CHECK(near(exactAt(c.layer(0), c.color, 1, 1)[4], .6f, 1e-3f) && near(exactAt(c.layer(0), c.color, 1, 1)[1], .456f) && exactAt(c.layer(0), c.color, 5, 1)[4] == 1);
    // Pinceau et gomme : un trait plein puis à demi ; les valeurs hors du trait ne bougent pas
    d = exactDocument(deep, {{.5003f, .25f, .1f, 1}}, 40, 40);
    BrushSettings s;
    s.size = 20, s.hardness = 1, s.opacity = .5f;
    {
        BrushStroke stroke(d.layer(0), s, {0, 0, 0, 255}, false, d.bounds());
        stroke.begin(20, 20, 1);
        stroke.finish();
    }
    CHECK(near(exactAt(d.layer(0), d.color, 20, 20)[0], .5003f / 2, 1e-4f) && near(exactAt(d.layer(0), d.color, 2, 2)[0], .5003f));
    {
        BrushStroke stroke(d.layer(0), s, {0, 0, 0, 255}, true, d.bounds());
        stroke.begin(20, 20, 1);
        stroke.finish();
    }
    CHECK(near(exactAt(d.layer(0), d.color, 20, 20)[0], .5003f / 2, 1e-4f) && near(exactAt(d.layer(0), d.color, 20, 20)[3], .5f, 1e-4f));
    // PaintColor : la même couleur en RVB du document et dans ses couches ; encres choisies par l'outil
    const PaintColor red = PaintColor::fromSrgb(f.color, {1, .5f, 0, 1});
    CHECK(near(red.rgba[1], srgbToLinear(.5f)) && near(red.native[1], red.rgba[1]) && !red.picked);
    const float inks[5] = {.1f, .9f, .2f, .3f, 1};
    const Rgba8 shown = proxyPixel(c.color, inks);
    CHECK(!keptInk(c.color, {1, 2, 3, 255}));
    keepInk(c.color, shown, inks);
    const auto kept = keptInk(c.color, shown);
    const PaintColor picked = PaintColor::fromProxy(c.color, shown);
    CHECK(kept && near((*kept)[1], .9f) && picked.picked && near(picked.native[3], .3f));
    float px[5] = {.5f, .1f, .4f, .1f, 1};
    paintPixel(c.color, px, picked, .5f, BlendMode::Normal, false, PaintMix::Fill);
    CHECK(near(px[0], .3f) && near(px[1], .5f) && near(px[3], .2f) && px[4] == 1);
    const float to[5] = {.1f, .5f, .4f, .2f, 0};
    mixPixel(c.color, px, to, .5f);
    CHECK(near(px[4], .5f) && near(px[0], .3f)); // vers un pixel transparent : seul l'alpha baisse
    TileBuffer tile;
    NativeTileWriter(tile, c.color, 0, 0).set(5, 6, inks);
    float back[5];
    readNative(tile, c.color, {5, 6, 1, 1}, back);
    CHECK(near(back[1], .9f) && tile.pixel(5, 6) == shown);
}

// ---------------------------------------------------------------- alignement, panorama, fusion

namespace {
// Une scène de taches sur un dégradé : assez de détails pour y trouver des points
std::vector<float> patchScene(int w, int h, uint64_t seed)
{
    img::pano::Random rng{seed};
    std::vector<float> out(size_t(w) * size_t(h));
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) out[size_t(y) * size_t(w) + size_t(x)] = 0.25f + 0.2f * float(x) / float(w);
    for (int n = std::max(40, w * h / 900); n-- > 0;) {
        const double cx = double(rng.below(size_t(w))), cy = double(rng.below(size_t(h))), r = 3.0 + double(rng.below(9));
        const float v = float(rng.below(1000)) / 1000.f;
        const bool square = rng.below(2) == 0;
        for (int y = std::max(0, int(cy - r)); y < std::min(h, int(cy + r) + 2); ++y)
            for (int x = std::max(0, int(cx - r)); x < std::min(w, int(cx + r) + 2); ++x) {
                const double dx = x - cx, dy = y - cy;
                if (square ? std::abs(dx) < r && std::abs(dy) < r * 0.6 : std::hypot(dx, dy) < r) out[size_t(y) * size_t(w) + size_t(x)] = v;
            }
    }
    return out;
}
// Vue w × h de la scène : map donne le point de la scène que montre un pixel
template <class F> img::pano::Gray viewOf(const std::vector<float>& scene, int sw, int sh, int w, int h, F map)
{
    img::pano::Gray g{w, h, std::vector<float>(size_t(w) * size_t(h)), {}};
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            const auto [sx, sy] = map(double(x), double(y));
            if (sx < 0 || sy < 0 || sx > sw - 1 || sy > sh - 1) continue;
            const int x0 = int(sx), y0 = int(sy), x1 = std::min(x0 + 1, sw - 1), y1 = std::min(y0 + 1, sh - 1);
            const float tx = float(sx - x0), ty = float(sy - y0);
            const auto at = [&](int px, int py) { return scene[size_t(py) * size_t(sw) + size_t(px)]; };
            g.luma[size_t(y) * size_t(w) + size_t(x)] = (at(x0, y0) * (1 - tx) + at(x1, y0) * tx) * (1 - ty) + (at(x0, y1) * (1 - tx) + at(x1, y1) * tx) * ty;
        }
    return g;
}
// Calque opaque gris d'après la scène : le pixel (x, y) du document prend le point (x + ox, y + oy) ; r : ce qu'il couvre
void paintScene(img::Layer& l, const std::vector<float>& scene, int sw, img::Rect r, int ox, int oy, float gain = 1)
{
    std::vector<uint8_t> row(size_t(r.w) * 4, 255);
    for (int y = 0; y < r.h; ++y) {
        for (int x = 0; x < r.w; ++x) {
            const float v = scene[size_t(r.y + y + oy) * size_t(sw) + size_t(r.x + x + ox)] * gain;
            for (int c = 0; c < 3; ++c) row[size_t(x) * 4 + size_t(c)] = uint8_t(std::lround(std::clamp(v, 0.f, 1.f) * 255));
        }
        l.pixels.writeRect({r.x - l.x, r.y + y - l.y, r.w, 1}, row.data(), std::ptrdiff_t(row.size()));
    }
}
} // namespace

void testPanorama()
{
    using namespace img::pano;
    const int sw = 640, sh = 300, w = 260, h = 220;
    const std::vector<float> scene = patchScene(sw, sh, 3);
    // Trois vues décalées, retrouvées au pixel près dans chaque projection plane
    const std::array<std::pair<double, double>, 3> offs{{{20, 30}, {190, 40}, {360, 25}}};
    std::vector<Features> feats;
    for (const auto& o : offs) feats.push_back(detect(viewOf(scene, sw, sh, w, h, [&](double x, double y) { return std::pair{x + o.first, y + o.second}; }), 700));
    const auto matches = matchPairs(feats);
    CHECK(matches.size() >= 2);
    for (const Layout layout : {Layout::Reposition, Layout::Collage, Layout::Perspective, Layout::Auto}) {
        AlignOptions o;
        o.layout = layout;
        o.reference = 1;
        const auto a = align(feats, matches, o);
        CHECK(a && a->reference == 1 && a->rms < 1);
        if (!a) continue;
        CHECK(a->layout == (layout == Layout::Auto ? Layout::Perspective : layout));
        for (size_t i = 0; i < 3; ++i) {
            CHECK(a->placements[i].has_value());
            if (!a->placements[i]) continue;
            const auto [u, v] = a->placements[i]->forward(50, 60);
            CHECK(std::abs(u - (50 + offs[i].first - offs[1].first)) < 1 && std::abs(v - (60 + offs[i].second - offs[1].second)) < 1);
        }
    }
    // Une vue en perspective
    const img::Homography q{{1.05, 0.03, 180, -0.02, 1, 35, 0.0001, -0.00005, 1}};
    const std::vector<Features> two{feats[0], detect(viewOf(scene, sw, sh, w, h, [&](double x, double y) { return q.apply(x, y); }), 700)};
    AlignOptions o;
    o.layout = Layout::Perspective;
    o.reference = 0;
    const auto p = align(two, matchPairs(two), o);
    CHECK(p && p->placements[1]);
    if (p && p->placements[1])
        for (const auto& [x, y] : {std::pair{20., 30.}, {70., 180.}, {40., 100.}}) {
            const auto [sx, sy] = q.apply(x, y);
            const auto [u, v] = p->placements[1]->forward(x, y);
            CHECK(std::abs(u - (sx - 20)) < 1.5 && std::abs(v - (sy - 30)) < 1.5);
        }
    // Un appareil qui tourne de 25° : la focale se retrouve, et la projection cylindrique place les vues
    const double f = 300, turn = 25 * std::numbers::pi / 180;
    const std::vector<float> wide = patchScene(1400, 500, 9);
    std::vector<Features> pans;
    for (int k = -1; k <= 1; ++k)
        pans.push_back(detect(viewOf(wide, 1400, 500, 320, 240, [&](double x, double y) {
            const double dx = x - 160, dy = y - 120;
            return std::pair{700 + f * (std::atan2(dx, f) + k * turn), 250 + f * dy / std::hypot(dx, f)};
        }), 700));
    o.layout = Layout::Cylindrical;
    o.reference = 1;
    const auto c = align(pans, matchPairs(pans), o);
    CHECK(c && std::abs(c->focal - f) / f < 0.1 && c->rms < 1.5);
    if (c && c->placements[2]) CHECK(std::abs(c->placements[2]->forward(160, 120).first - (160 + c->focal * turn)) < 4);
    // Aller et retour dans les trois projections, distorsion comprise
    for (const Projection pr : {Projection::Plane, Projection::Cylinder, Projection::Sphere}) {
        const Placement pl{pr, 400, {200, 150}, 0.05, {{0.98, -0.1, 30, 0.1, 0.98, -12, 0, 0, 1}}};
        const auto [u, v] = pl.forward(123, 280);
        const auto back = Inverse(pl)(u, v);
        CHECK(back && std::abs((*back)[0] - 123) < 1e-6 && std::abs((*back)[1] - 280) < 1e-6);
        const auto [u2, v2] = pl.scaled(2).forward(246, 560);
        CHECK(std::abs(u2 - 2 * u) < 1e-6 && std::abs(v2 - 2 * v) < 1e-6);
    }
    // Sans rapport : aucune paire
    const std::vector<Features> strangers{feats[0], detect(viewOf(patchScene(sw, sh, 77), sw, sh, w, h, [](double x, double y) { return std::pair{x, y}; }), 700)};
    CHECK(matchPairs(strangers).empty());
    // Gain d'exposition : la seconde image, 30 % plus claire, est ramenée à la première
    std::vector<Region> regions(2);
    for (int i = 0; i < 2; ++i) {
        Region& r = regions[size_t(i)];
        r = {i * 60, 0, 120, 80, 3, {}, std::vector<float>(120 * 80, 1.f)};
        for (int y = 0; y < 80; ++y)
            for (int x = 0; x < 120; ++x)
                for (int k = 0; k < 3; ++k) r.px.push_back((0.3f + 0.1f * float((x + r.x0) % 17) / 17.f) * (i ? 1.3f : 1.f));
    }
    const Photometric photo = photometric(regions, nullptr, true, false);
    CHECK(std::abs(photo.gains[1][0] / photo.gains[0][0] - 1.3f) < 0.03f);
    // Raccord : deux images qui se recouvrent de moitié gardent chacune leur côté
    std::vector<std::vector<float>> luma(2, std::vector<float>(30 * 10, 0.5f));
    std::vector<std::vector<uint8_t>> cover(2, std::vector<uint8_t>(30 * 10));
    for (int i = 0; i < 300; ++i) cover[0][size_t(i)] = i % 30 < 20, cover[1][size_t(i)] = i % 30 >= 10;
    const std::vector<int> labels = seamLabels(30, 10, luma, cover, {0, 1});
    for (int y = 0; y < 10; ++y) CHECK(labels[size_t(y) * 30] == 0 && labels[size_t(y) * 30 + 29] == 1);
    // Fusion multibande : deux aplats égaux rendent le même aplat, sans trou
    for (Region& r : regions) std::fill(r.px.begin(), r.px.end(), 0.4f);
    std::vector<std::vector<float>> weights(2, std::vector<float>(120 * 80));
    for (int i = 0; i < 120 * 80; ++i) weights[0][size_t(i)] = i % 120 < 90, weights[1][size_t(i)] = i % 120 >= 30;
    const auto [px, cov] = multiband(180, 80, regions, weights, blendLevels(180, 80));
    CHECK(std::ranges::all_of(px, [](float v) { return std::abs(v - 0.4f) < 1e-3f; }) && std::ranges::all_of(cov, [](float v) { return v == 1.f; }));
}

void testDirectAndFocusStack()
{
    using namespace img::pano;
    // Décalage, échelle et exposition d'une même vue presque superposée
    const int sw = 420, sh = 340;
    const std::vector<float> scene = patchScene(sw, sh, 5);
    const Gray ref = viewOf(scene, sw, sh, 360, 280, [](double x, double y) { return std::pair{x + 30, y + 30}; });
    Gray moved = viewOf(scene, sw, sh, 360, 280, [](double x, double y) { return std::pair{(x - 180) * 1.01 + 180 + 33.5, (y - 140) * 1.01 + 140 + 28}; });
    for (float& v : moved.luma) v = v * 0.8f + 0.05f;
    const Registration r = registerDirect(ref, moved, Motion::Similarity, {});
    CHECK(r.correlation > 0.95);
    const auto [u, v] = r.pose.matrix(360, 280).apply(180, 140);
    CHECK(std::abs(u - 183.5) < 0.5 && std::abs(v - 138) < 0.5 && std::abs(r.pose.v[2] - 1.01) < 0.004);
    // Deux mises au point : la gauche nette dans l'une, la droite dans l'autre ; la fusion retrouve la scène
    const int w = 200, h = 160;
    Gray sharp = viewOf(scene, sw, sh, w, h, [](double x, double y) { return std::pair{x + 50, y + 50}; });
    for (int i = 0; i < w * h; ++i) sharp.luma[size_t(i)] = sharp.luma[size_t(i)] * 0.8f + ((i % w * 7 + i / w * 13) % 5 == 0 ? 0.1f : 0.f); // du grain partout
    std::vector<float> soft(sharp.luma.size());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float s = 0;
            for (int dy = -4; dy <= 4; ++dy)
                for (int dx = -4; dx <= 4; ++dx) s += sharp.luma[size_t(std::clamp(y + dy, 0, h - 1)) * size_t(w) + size_t(std::clamp(x + dx, 0, w - 1))];
            soft[size_t(y) * size_t(w) + size_t(x)] = s / 81;
        }
    std::vector<std::vector<float>> im(2, sharp.luma);
    for (size_t i = 0; i < soft.size(); ++i) im[i % size_t(w) < size_t(w) / 2 ? 1 : 0][i] = soft[i];
    const std::vector<std::vector<float>> alpha(2, std::vector<float>(soft.size(), 1.f));
    const auto weights = img::stackWeights(w, h, im, alpha);
    double left = 0, right = 0, error = 0, softError = 0;
    const std::vector<float> fused = img::fuseStack(w, h, 1, im, im, alpha);
    for (size_t i = 0; i < soft.size(); ++i) {
        (i % size_t(w) < size_t(w) / 2 ? left : right) += double(weights[i % size_t(w) < size_t(w) / 2 ? 0 : 1][i]);
        CHECK(weights[0][i] + weights[1][i] == 1.f);
        error += std::abs(fused[i] - sharp.luma[i]);
        softError += std::abs(soft[i] - sharp.luma[i]);
    }
    CHECK(left > 0.9 * double(soft.size()) / 2 && right > 0.9 * double(soft.size()) / 2);
    CHECK(error < 0.15 * softError);
    // Une petite image n'a pas de pyramide
    CHECK(img::fuseStack(8, 8, 1, {std::vector<float>(64, 0.5f), std::vector<float>(64, 0.5f)}, {std::vector<float>(64, 0.5f), std::vector<float>(64, 0.5f)},
                         {std::vector<float>(64, 1.f), std::vector<float>(64, 1.f)})[10] == 0.5f);
}

void testAutoAlign()
{
    const int sw = 640, sh = 400;
    const std::vector<float> scene = patchScene(sw, sh, 11);
    // Deux calques plein cadre, le second montre la scène décalée de (90, 12)
    const auto make = [&] {
        img::Document d(300, 240);
        d.addLayer("bas");
        paintScene(d.layer(0), scene, sw, d.bounds(), 40, 50);
        d.addLayer("haut");
        paintScene(d.layer(1), scene, sw, d.bounds(), 130, 62);
        d.setLayerSelected(0, true);
        return d;
    };
    const auto matches = [&](const img::Document& d, int ox, int oy) { // chaque calque montre la scène à cette place
        int wrong = 0;
        for (int i = 0; i < d.layerCount(); ++i)
            for (int y = 5; y < d.height() - 5; y += 7)
                for (int x = 5; x < d.width() - 5; x += 7) {
                    const img::Rgba8 c = d.layer(i).pixelAt(x, y);
                    if (c.a == 255) wrong += std::abs(int(c.r) - int(std::lround(scene[size_t(y + oy) * size_t(sw) + size_t(x + ox)] * 255))) > 60;
                }
        return wrong;
    };
    img::AutoAlignOptions o;
    for (const auto layout : {img::pano::Layout::Reposition, img::pano::Layout::Collage, img::pano::Layout::Perspective, img::pano::Layout::Auto}) {
        img::Document d = make();
        o.layout = layout;
        const auto r = img::autoAlignLayers(d, o, "Calque 0");
        CHECK(r.ok() && r.unplaced == 0);
        // Le calque du bas reste en (0, 0) ; la zone de travail s'agrandit jusqu'au bord de l'autre
        CHECK(std::abs(d.width() - 390) <= 1 && std::abs(d.height() - 252) <= 1);
        CHECK(matches(d, 40, 50) < 40);
        CHECK(d.layer(0).pixelAt(299, 239).a == 255 && d.layer(0).pixelAt(301, 100).a == 0 && d.layer(1).pixelAt(95, 20).a == 255);
    }
    // La référence est le calque verrouillé ; celui du bas part vers la gauche et tout est ramené en (0, 0), sauf elle
    o.layout = img::pano::Layout::Reposition;
    img::Document locked = make();
    locked.layer(1).locks = img::LockPosition;
    CHECK(img::autoAlignLayers(locked, o, "Calque 0").ok());
    CHECK(locked.width() == 300 && locked.height() == 240 && img::contentBounds(locked.layer(1)) == (img::Rect{0, 0, 300, 240}));
    CHECK(std::abs(img::contentBounds(locked.layer(0)).x + 90) <= 1);
    // Deux calques verrouillés : refusé, rien ne change
    locked = make();
    locked.layer(0).locks = locked.layer(1).locks = img::LockAll;
    const auto refused = img::autoAlignLayers(locked, o, "Calque 0");
    CHECK(refused.error == img::AutoAlignResult::Error::Locked && refused.layer == "haut" && img::contentBounds(locked.layer(1)) == locked.bounds());
    // L'arrière-plan est la référence, et devient « Calque 0 » parce que la zone de travail s'agrandit ; un calque non
    // sélectionné suit l'origine
    img::Document bg = make();
    bg.layer(0).background = true;
    bg.layer(0).name = "Arrière-plan";
    bg.addLayer("autre");
    bg.layer(2).pixels.fillRect({10, 10, 5, 5}, {255, 0, 0, 255});
    bg.setActive(1);
    bg.setLayerSelected(0, true);
    CHECK(img::autoAlignLayers(bg, o, "Calque 0").ok());
    CHECK(!bg.hasBackground() && bg.layer(0).name == "Calque 0" && bg.layer(2).pixelAt(12, 12).r == 255);
    // Un masque suit son calque
    img::Document masked = make();
    masked.layer(1).mask.emplace(uint8_t(255));
    masked.layer(1).mask->pixels.fillRect({100, 100, 40, 40}, {0, 0, 0, 255});
    CHECK(img::autoAlignLayers(masked, o, "Calque 0").ok());
    CHECK(masked.layer(1).mask->value(210, 132) == 0 && masked.layer(1).mask->value(120, 112) == 255);
    // Cylindrique : tous les calques sont reprojetés
    img::Document cyl = make();
    o.layout = img::pano::Layout::Cylindrical;
    CHECK(img::autoAlignLayers(cyl, o, "Calque 0").ok() && cyl.layer(0).pixelAt(150, 120).a == 255);
    // Presque superposés et flous : par intensité
    img::Document bracket(200, 160);
    const auto smooth = [](double x, double y) { return 0.5 + 0.2 * std::sin(x / 23) * std::cos(y / 19) + 0.2 * std::sin((x + y) / 31); };
    for (int k = 0; k < 2; ++k) {
        bracket.addLayer(k ? "b" : "a");
        std::vector<float> px(200 * 160);
        for (int y = 0; y < 160; ++y)
            for (int x = 0; x < 200; ++x) px[size_t(y) * 200 + size_t(x)] = float(smooth(x + 3 * k, y - 2 * k));
        paintScene(bracket.layer(k), px, 200, bracket.bounds(), 0, 0);
    }
    bracket.setLayerSelected(0, true);
    o.layout = img::pano::Layout::Auto;
    CHECK(img::autoAlignLayers(bracket, o, "Calque 0").ok());
    const img::Rect moved = img::contentBounds(bracket.layer(1));
    CHECK(std::abs(moved.x - 3) <= 1 && std::abs(moved.y) <= 1 && bracket.width() >= 202);
    // Sans rapport
    img::Document strangers(300, 240);
    strangers.addLayer("a");
    paintScene(strangers.layer(0), scene, sw, strangers.bounds(), 0, 0);
    strangers.addLayer("b");
    paintScene(strangers.layer(1), patchScene(300, 240, 99), 300, strangers.bounds(), 0, 0);
    strangers.setLayerSelected(0, true);
    CHECK(img::autoAlignLayers(strangers, o, "Calque 0").error == img::AutoAlignResult::Error::NoDetail);
    strangers.setActive(0);
    CHECK(img::autoAlignLayers(strangers, o, "Calque 0").error == img::AutoAlignResult::Error::TooFew);
}

void testAutoBlend()
{
    const int sw = 400, sh = 300;
    const std::vector<float> scene = patchScene(sw, sh, 21);
    // Gauche (0 à 240) et droite (160 à 400), la seconde plus claire
    const auto make = [&](float gain = 1) {
        img::Document d(sw, sh);
        d.addLayer("gauche");
        paintScene(d.layer(0), scene, sw, {0, 0, 240, sh}, 0, 0);
        d.addLayer("droite");
        paintScene(d.layer(1), scene, sw, {160, 0, 240, sh}, 0, 0, gain);
        d.setLayerSelected(0, true);
        return d;
    };
    img::Document d = make(0.8f);
    CHECK(img::canAutoBlend(d));
    CHECK(img::autoBlendLayers(d, {false, true}, "Calque 0", "Fusionné").ok());
    // Un masque par calque, complémentaires, et le calque fusionné actif au-dessus
    CHECK(d.layerCount() == 3 && d.active() == 2 && d.layer(2).name == "Fusionné 1" && !d.layer(2).mask);
    CHECK(d.layer(0).mask && d.layer(1).mask);
    for (int y = 0; y < sh; y += 11) {
        CHECK(d.layer(0).mask->value(5, y) == 255 && d.layer(1).mask->value(5, y) == 0 && d.layer(0).mask->value(395, y) == 0 && d.layer(1).mask->value(395, y) == 255);
        for (int x = 160; x < 240; x += 5) CHECK(d.layer(0).mask->value(x, y) + d.layer(1).mask->value(x, y) == 255);
        CHECK(d.layer(2).pixelAt(200, y).a == 255);
    }
    // Sans tons continus : les masques seulement ; l'arrière-plan d'un panorama de deux calques reste sans masque
    d = make();
    d.layer(0).background = true;
    CHECK(img::autoBlendLayers(d, {false, false}, "Calque 0", "Fusionné").ok());
    CHECK(d.layerCount() == 2 && d.hasBackground() && !d.layer(0).mask && d.layer(1).mask);
    CHECK(d.layer(1).mask->value(200, 100) == 0 && d.layer(1).mask->value(300, 100) == 255);
    // Pile de deux images sans fondu : celle du dessous reste entière
    d = make();
    CHECK(img::autoBlendLayers(d, {true, false}, "Calque 0", "Fusionné").ok());
    CHECK(d.layer(0).mask && d.layer(0).mask->value(300, 10) == 255 && d.layer(1).mask->value(50, 10) == 0);
    d = make();
    CHECK(img::autoBlendLayers(d, {true, true}, "Calque 0", "Fusionné").ok() && d.layerCount() == 3 && d.layer(2).pixelAt(390, 150).a == 255);
    // Un groupe simple prête son calque ; texte et objets dynamiques refusent la commande
    d = make();
    d.setActive(1);
    const int g = d.groupLayers(1, 1, "Groupe");
    d.setActive(g);
    d.setLayerSelected(0, true);
    const img::BlendSources from = img::blendSources(d);
    CHECK(from.layers == (std::vector<int>{0, 1}) && from.entries == (std::vector<int>{0, g}));
    CHECK(img::autoBlendLayers(d, {false, true}, "Calque 0", "Fusionné").ok());
    CHECK(d.layer(1).mask && !d.layer(g).mask && d.active() == g + 1 && d.depth(g + 1) == 0 && d.validTree());
    const int stamp = img::stampEntries(d, {0, g}, "Groupe (fusionné)");
    CHECK(stamp == g + 1 && d.layer(stamp).pixelAt(5, 5).a == 255 && d.layer(stamp).pixelAt(395, 5).a == 255 && d.selectedLayers() == std::vector<int>{stamp});
    d = make();
    d.layer(0).text = std::make_shared<const img::TextContent>();
    CHECK(!img::canAutoBlend(d));
    // Les valeurs d'un document de 16 bits restent exactes hors du raccord
    d = make();
    CHECK(img::convertDepth(d, img::SampleType::U16, false, "", ""));
    d.setLayerSelected(0, true);
    CHECK(img::autoBlendLayers(d, {false, true}, "Calque 0", "Fusionné").ok() && d.layer(2).pixelAt(20, 20).a == 255);
    CHECK(std::abs(int(d.layer(2).pixelAt(20, 20).r) - int(d.layer(0).pixelAt(20, 20).r)) <= 3);
}

void testPhotomerge()
{
    const int sw = 640, sh = 300;
    const std::vector<float> scene = patchScene(sw, sh, 31);
    const auto photo = [&](int ox, int oy, float gain = 1) {
        img::Document d(260, 220);
        d.addLayer("photo");
        paintScene(d.layer(0), scene, sw, d.bounds(), ox, oy, gain);
        return d;
    };
    const auto sources = [&] { return std::vector<img::MergeSource>{{"a.png", photo(20, 30)}, {"b.png", photo(190, 40, 0.9f)}, {"c.png", photo(360, 25)}}; };
    img::PhotomergeOptions o;
    img::PhotomergeResult r = img::photomerge(sources(), o, "a.png (fusionné)");
    CHECK(r.aligned && r.unplaced == 0 && r.doc && r.before);
    if (!r.doc || !r.before) return;
    CHECK(std::abs(r.doc->width() - 600) <= 4 && std::abs(r.doc->height() - 235) <= 4);
    // Le premier fichier en haut, un masque par image ; l'instantané garde les calques alignés sans masque
    CHECK(r.doc->layerCount() == 3 && r.doc->layer(2).name == "a.png" && r.doc->layer(0).name == "c.png" && r.doc->layer(1).mask);
    CHECK(!r.before->layer(1).mask && r.before->layer(1).uid == r.doc->layer(1).uid);
    std::vector<uint8_t> px(size_t(r.doc->width()) * size_t(r.doc->height()) * 4);
    r.doc->composite(r.doc->bounds(), px.data(), std::ptrdiff_t(r.doc->width()) * 4);
    int bad = 0;
    for (int y = 25; y < 210; y += 5)
        for (int x = 10; x < 590; x += 5) bad += px[(size_t(y) * size_t(r.doc->width()) + size_t(x)) * 4 + 3] != 255;
    CHECK(bad == 0); // sans trou entre les images
    // Sans fusion : les calques alignés ; remplissage : un calque de plus, sans pixel transparent
    o.blend = false;
    r = img::photomerge(sources(), o, "");
    CHECK(r.doc && r.doc->layerCount() == 3 && !r.doc->layer(0).mask && !r.before);
    o.blend = o.fill = o.vignette = true;
    r = img::photomerge(sources(), o, "a.png (fusionné)");
    CHECK(r.doc && r.doc->layerCount() == 4 && r.doc->active() == 3 && r.doc->layer(3).name == "a.png (fusionné)" && r.doc->hasSelection());
    if (r.doc) CHECK(r.doc->layer(3).pixelAt(0, 0).a == 255 && r.doc->layer(3).pixelAt(r.doc->width() - 1, r.doc->height() - 1).a == 255);
    // Une image étrangère garde son calque en (0, 0)
    std::vector<img::MergeSource> mixed = sources();
    img::Document other(100, 80);
    other.addLayer("x");
    paintScene(other.layer(0), patchScene(100, 80, 5), 100, other.bounds(), 0, 0);
    mixed.push_back({"x.png", other});
    o = {};
    r = img::photomerge(std::move(mixed), o, "");
    CHECK(r.aligned && r.unplaced == 1 && r.doc && r.doc->layerCount() == 4 && r.doc->layer(0).name == "x.png" && img::contentBounds(r.doc->layer(0)) == (img::Rect{0, 0, 100, 80}));
    // Rien ne s'aligne : côte à côte, 10 pixels entre les images
    r = img::photomerge({{"x.png", other}, {"a.png", photo(20, 30)}}, o, "");
    CHECK(!r.aligned && r.unplaced == 2 && r.width == 370 && r.height == 220 && r.doc && r.doc->layer(1).name == "x.png" && !r.doc->layer(1).mask);
    // Une première image CMJN donne un panorama RVB
    std::vector<img::MergeSource> inks = sources();
    CHECK(img::convertMode(inks[0].doc, img::ColorMode::Cmyk, false, ""));
    r = img::photomerge(std::move(inks), o, "");
    CHECK(r.aligned && r.doc && r.doc->color.format.mode == img::ColorMode::Rgb);
}

// ---------------------------------------------------------------- fichiers de nuancier (palette/tests.rs de craft-libs)

static std::array<int, 3> rgb8Of(const SwatchColor& c)
{
    const auto v = c.toSrgb();
    return {int(std::lround(v[0] * 255)), int(std::lround(v[1] * 255)), int(std::lround(v[2] * 255))};
}

static bool sameSwatchColor(const SwatchColor& a, const SwatchColor& b)
{
    if (a.model != b.model) return false;
    if (a.model == SwatchColor::Model::Book) return a == b;
    const int n = a.model == SwatchColor::Model::Cmyk ? 4 : a.model == SwatchColor::Model::Gray ? 1 : 3;
    for (int i = 0; i < n; ++i)
        if (std::abs(a.v[i] - b.v[i]) >= 1e-3f) return false;
    return true;
}

static std::vector<uint8_t> u16be(uint16_t v) { return {uint8_t(v >> 8), uint8_t(v)}; }

// Un .aco avec des nuances RVB, TSL, CMJN, Lab, gris et de nuancier fait l'aller-retour, chaque couleur dans son modèle
static void testSwatchAcoRoundTrip()
{
    const std::vector<std::pair<std::string, SwatchColor>> colors = {
        {"Red", SwatchColor::rgb(1, 0, 0.25f)},          {"Hue", SwatchColor::hsb(120, 0.5f, 0.75f)},
        {"Cyan ink", SwatchColor::cmyk(1, 0, 0.25f, 0.1f)}, {"Lab", SwatchColor::lab(53, -80, 67.5f)},
        {"Gray", SwatchColor::gray(0.4f)},                {"Book 日本", SwatchColor::book(3, {1, 2, 3, 4})},
    };
    SwatchGroup all{"All", {}};
    for (const auto& [n, c] : colors) all.entries.push_back(SwatchEntry::make(n, c));
    const auto w = writeSwatches({all}, SwatchFormat::Aco);
    CHECK(!w.error && w.report.notes.empty());
    const auto r = readSwatches(w.bytes, "Brand.aco");
    CHECK(!r.error);
    CHECK((r.report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::BookColors, 1}}));
    CHECK(r.groups.size() == 1 && r.groups[0].name == "Brand" && r.groups[0].entries.size() == colors.size());
    for (size_t i = 0; i < colors.size() && i < r.groups[0].entries.size(); ++i) {
        CHECK(r.groups[0].entries[i].name == colors[i].first);
        CHECK(sameSwatchColor(colors[i].second, *r.groups[0].entries[i].colorOf()));
    }
    // Une section version 1 d'abord, puis la version 2 avec les noms
    CHECK(w.bytes.size() > 4 && w.bytes[0] == 0 && w.bytes[1] == 1 && w.bytes[2] == 0 && w.bytes[3] == 6);
    const uint8_t v2[4] = {0, 2, 0, 6};
    CHECK(std::search(w.bytes.begin(), w.bytes.end(), v2, v2 + 4) != w.bytes.end());
    // Un .aco de version 1 seule : nuances sans nom, « Nuancier N »
    std::vector<uint8_t> v1(w.bytes.begin(), w.bytes.begin() + 4 + 6 * 10);
    const auto r1 = readSwatches(v1, "x.aco");
    CHECK(!r1.error && r1.groups[0].entries.size() == 6 && r1.groups[0].entries[1].name == "Nuancier 2");
    // Tronqué
    std::vector<uint8_t> cut(w.bytes.begin(), w.bytes.begin() + 20);
    const auto rc = readSwatches(cut, "x.aco");
    CHECK(rc.error && rc.error->kind == SwatchError::Kind::Malformed && rc.error->format == SwatchFormat::Aco);
}

// .ase garde les groupes et les tons directs ; .aco les aplatit et le dit
static void testSwatchAseGroups()
{
    SwatchEntry spot = SwatchEntry::make("Spot Orange", SwatchColor::cmyk(0, 0.5f, 1, 0));
    spot.kind = SwatchKind::Spot;
    const std::vector<SwatchGroup> groups = {
        {"Brand", {SwatchEntry::make("Blue", SwatchColor::rgb(0, 0, 1)), spot}},
        {"Greys", {SwatchEntry::make("Mid", SwatchColor::gray(0.5f))}},
    };
    const auto ase = writeSwatches(groups, SwatchFormat::Ase);
    CHECK(!ase.error && ase.report.notes.empty());
    const auto back = readSwatches(ase.bytes, "x.ase");
    CHECK(!back.error && back.groups.size() == 2);
    if (back.groups.size() == 2) {
        CHECK(back.groups[0].name == "Brand" && back.groups[1].name == "Greys");
        CHECK(back.groups[0].entries[1].kind == SwatchKind::Spot);
        CHECK(sameSwatchColor(*back.groups[0].entries[1].colorOf(), *groups[0].entries[1].colorOf()));
        CHECK(sameSwatchColor(*back.groups[1].entries[0].colorOf(), SwatchColor::gray(0.5f)));
    }

    // Une couleur d'un modèle non lu est sautée et comptée
    std::vector<uint8_t> unknown = u16be(4);
    for (char16_t c : u"Odd") {
        const auto u = u16be(c);
        unknown.insert(unknown.end(), u.begin(), u.end());
    }
    unknown.insert(unknown.end(), {0, 0, 'X', 'Y', 'Z', ' '});
    unknown.insert(unknown.end(), 12, 0);
    unknown.insert(unknown.end(), {0, 2});
    std::vector<uint8_t> file = ase.bytes;
    const auto kind = u16be(0x0001);
    file.insert(file.end(), kind.begin(), kind.end());
    const uint32_t len = static_cast<uint32_t>(unknown.size());
    file.insert(file.end(), {uint8_t(len >> 24), uint8_t(len >> 16), uint8_t(len >> 8), uint8_t(len)});
    file.insert(file.end(), unknown.begin(), unknown.end());
    ++file[11]; // un bloc de plus
    const auto skipped = readSwatches(file, "x.ase");
    CHECK((!skipped.error && skipped.report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::Skipped, 1}}));
    CHECK(countSwatches(skipped.groups) == 3);
    // La couleur sautée ne laisse pas de groupe hors groupe vide
    CHECK(skipped.groups.size() == 2);
    // Une couleur hors groupe donne un groupe au nom du fichier, en tête
    std::vector<uint8_t> loose = ase.bytes;
    const std::vector<uint8_t> blue(ase.bytes.begin() + 12 + 6 + 14, ase.bytes.begin() + 12 + 6 + 14 + 6 + 30);
    loose.insert(loose.end(), blue.begin(), blue.end());
    ++loose[11];
    const auto rl = readSwatches(loose, "Loose.ase");
    CHECK(!rl.error && rl.groups.size() == 3 && rl.groups[0].name == "Loose" && rl.groups[0].entries.size() == 1);

    const auto aco = writeSwatches(groups, SwatchFormat::Aco);
    CHECK((aco.report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::GroupsFlattened, 0}, {SwatchNote::Kind::KindsDropped, 1}}));
    const auto flat = readSwatches(aco.bytes, "x.aco");
    CHECK(flat.groups.size() == 1 && flat.groups[0].entries.size() == 3);

    // Signature absente, version inconnue
    std::vector<uint8_t> bad = ase.bytes;
    bad[5] = 9;
    const auto rb = readSwatches(bad, "x.ase");
    CHECK(rb.error && rb.error->kind == SwatchError::Kind::Malformed);
}

// Chaque format laisse de côté les nuances sans couleur et les compte une fois, après ses autres notes ; couleurs,
// teintes et Repérage sont écrits. Un nuancier de dégradés, motifs et Sans seuls est vide.
static void testSwatchPaintsSkipped()
{
    SwatchEntry registration = SwatchEntry::make("Registration", SwatchColor::cmyk(1, 1, 1, 1));
    registration.kind = SwatchKind::Registration;
    CHECK(registration.isReserved());
    const std::vector<SwatchEntry> paints = {SwatchEntry::withPaint("Sky", SwatchPaint::Gradient), SwatchEntry::withPaint("Dots", SwatchPaint::Pattern),
                                             SwatchEntry::withPaint("None", SwatchPaint::None)};
    SwatchEntry pink = SwatchEntry::make("Pink", SwatchColor::rgb(1, 0.5f, 0.5f));
    pink.paint = SwatchPaint::Tint;
    pink.tintBase = "Red";
    pink.tint = 0.5f;
    std::vector<SwatchEntry> entries = {SwatchEntry::make("Red", SwatchColor::rgb(1, 0, 0)), pink, registration};
    entries.insert(entries.end(), paints.begin(), paints.end());
    const std::vector<SwatchGroup> groups = {{"All", entries}};
    for (SwatchFormat f : kSwatchFormats) {
        const auto w = writeSwatches(groups, f);
        CHECK(!w.error);
        CHECK(std::count_if(w.report.notes.begin(), w.report.notes.end(), [](const SwatchNote& n) { return n.kind == SwatchNote::Kind::PaintsSkipped; }) == 1);
        CHECK(!w.report.notes.empty() && w.report.notes.back() == (SwatchNote{SwatchNote::Kind::PaintsSkipped, 3}));
        if (swatchCanRead(f)) {
            const auto r = readSwatches(w.bytes, std::string("x.") + swatchExtension(f));
            CHECK(!r.error && countSwatches(r.groups) == 3);
        }
        const auto empty = writeSwatches({{"Paints", paints}}, f);
        CHECK(empty.error && empty.error->kind == SwatchError::Kind::Empty);
    }
}

// .act : 772 octets, nombre de couleurs et indice transparent ; 256 couleurs au plus ; RVB 8 bits seulement
static void testSwatchAct()
{
    SwatchEntry spot = SwatchEntry::make("Ink", SwatchColor::cmyk(0, 0, 0, 1));
    spot.kind = SwatchKind::Spot;
    const std::vector<SwatchGroup> groups = {{"A", {SwatchEntry::make("Red", SwatchColor::rgb(1, 0, 0)), spot}},
                                             {"B", {SwatchEntry::make("Book", SwatchColor::book(3, {1, 2, 3, 4})),
                                                    SwatchEntry::make("Teal", SwatchColor::hsb(180, 1, 0.5f))}}};
    const auto w = writeSwatches(groups, SwatchFormat::Act);
    CHECK(!w.error && w.bytes.size() == 772);
    CHECK((w.report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::GroupsFlattened, 0}, {SwatchNote::Kind::BookColors, 1},
                                                     {SwatchNote::Kind::ConvertedToRgb, 1}, {SwatchNote::Kind::KindsDropped, 1}}));
    CHECK(w.bytes[768] == 0 && w.bytes[769] == 3 && w.bytes[770] == 0xFF && w.bytes[771] == 0xFF);
    CHECK(w.bytes[0] == 255 && w.bytes[1] == 0 && w.bytes[6] == 0 && w.bytes[7] == 128 && w.bytes[8] == 128);
    const auto r = readSwatches(w.bytes, "Web.act");
    CHECK(!r.error && r.report.notes.empty() && r.groups.size() == 1 && r.groups[0].name == "Web" && r.groups[0].entries.size() == 3);
    CHECK(r.groups[0].entries[2].name == "Nuancier 3");
    // Indice transparent : signalé, numéroté à partir de 1
    std::vector<uint8_t> t = w.bytes;
    t[771] = 1, t[770] = 0;
    CHECK((readSwatches(t, "x.act").report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::TransparentKept, 2}}));
    // 768 octets : 256 couleurs
    std::vector<uint8_t> bare(w.bytes.begin(), w.bytes.begin() + 768);
    CHECK(readSwatches(bare, "x.act").groups[0].entries.size() == 256);
    // Plus de 256 couleurs : coupées
    SwatchGroup many{"M", {}};
    for (int i = 0; i < 300; ++i) many.entries.push_back(SwatchEntry::make("c", SwatchColor::rgb(0, 0, 0)));
    CHECK((writeSwatches({many}, SwatchFormat::Act).report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::Truncated, 44}}));
}

// .gpl : groupes en « # Group: », RVB 8 bits nommé ; .css en propriétés numérotées
static void testSwatchGplCss()
{
    SwatchEntry spot = SwatchEntry::make("Spot Blue", SwatchColor::rgb(0, 0, 1));
    spot.kind = SwatchKind::Spot;
    const std::vector<SwatchGroup> groups = {{"Brand", {SwatchEntry::make("Brand Blue", SwatchColor::rgb(62 / 255.f, 99 / 255.f, 221 / 255.f)), spot}},
                                             {"Ink", {SwatchEntry::make("brand-blue", SwatchColor::gray(1))}}};
    const auto gpl = writeSwatches(groups, SwatchFormat::Gpl);
    const std::string text(gpl.bytes.begin(), gpl.bytes.end());
    CHECK(text == "GIMP Palette\nName: Brand\nColumns: 0\n#\n# Group: Brand\n 62  99 221\tBrand Blue\n  0   0 255\tSpot Blue\n# Group: Ink\n  0   0   0\tbrand-blue\n");
    CHECK((gpl.report.notes == std::vector<SwatchNote>{{SwatchNote::Kind::ConvertedToRgb, 1}, {SwatchNote::Kind::KindsDropped, 1}}));
    const auto r = readSwatches(gpl.bytes, "p.gpl");
    CHECK(!r.error && r.groups.size() == 2 && r.groups[1].name == "Ink" && r.groups[0].entries[0].name == "Brand Blue");
    // Sans groupe : un groupe au nom du fichier ; BOM, lignes invalides ignorées, nom vide numéroté
    const std::string plain = "\xEF\xBB\xBFGIMP Palette\nName: x\n# commentaire\n255 0 0 Rouge vif\n1 2\n300 0 0 Trop\n0 0 255\n";
    const auto rp = readSwatches(std::vector<uint8_t>(plain.begin(), plain.end()), "Mes couleurs.gpl");
    CHECK(!rp.error && rp.groups.size() == 1 && rp.groups[0].name == "Mes couleurs" && rp.groups[0].entries.size() == 2);
    CHECK(rp.groups[0].entries[0].name == "Rouge vif" && rp.groups[0].entries[1].name == "Nuancier 2");

    const auto css = writeSwatches(groups, SwatchFormat::Css);
    const std::string c(css.bytes.begin(), css.bytes.end());
    CHECK(c == ":root {\n  /* Brand */\n  --brand-blue: #3e63dd;\n  --spot-blue: #0000ff; /* spot */\n  /* Ink */\n  --brand-blue-2: #000000;\n}\n");
    const auto rc = readSwatches(css.bytes, "x.css");
    CHECK(rc.error && rc.error->kind == SwatchError::Kind::CannotRead);
}

// Reconnaissance du format : contenu d'abord, puis nom, puis longueur d'un .act
static void testSwatchSniff()
{
    CHECK(swatchFormatFromName("dir/Brand.ASE") == SwatchFormat::Ase && !swatchFormatFromName("x.txt") && !swatchFormatFromName("aco"));
    CHECK(!swatchCanRead(SwatchFormat::Css) && swatchCanRead(SwatchFormat::Act));
    const auto aco = writeSwatches({{"G", {SwatchEntry::make("A", SwatchColor::rgb(1, 0, 0))}}}, SwatchFormat::Aco).bytes;
    CHECK(sniffSwatchFormat(aco, "x.bin") == SwatchFormat::Aco);
    CHECK(sniffSwatchFormat(aco, "x.act") == SwatchFormat::Aco); // pas la longueur d'un .act
    const std::string gpl = "  GIMP Palette\n";
    CHECK(sniffSwatchFormat(std::vector<uint8_t>(gpl.begin(), gpl.end()), "x.aco") == SwatchFormat::Gpl);
    // Un .act dont la première couleur est « 0, 1, x » : .act par son nom, et par sa longueur sans nom
    std::vector<uint8_t> act(772, 0);
    act[1] = 1, act[2] = 5, act[769] = 3, act[770] = act[771] = 0xFF;
    CHECK(sniffSwatchFormat(act, "x.act") == SwatchFormat::Act);
    CHECK(sniffSwatchFormat(act, "x") == SwatchFormat::Act);
    CHECK(!sniffSwatchFormat({1, 2, 3}, "x"));
    const auto r = readSwatches({1, 2, 3}, "x");
    CHECK(r.error && r.error->kind == SwatchError::Kind::UnknownFormat && !swatchErrorText(*r.error).empty());
}

// Affichage : RVB, TSL, gris, Lab D50, encres
static void testSwatchToSrgb()
{
    const auto near = [](std::array<float, 3> a, std::array<float, 3> b) {
        return std::abs(a[0] - b[0]) < 0.01f && std::abs(a[1] - b[1]) < 0.01f && std::abs(a[2] - b[2]) < 0.01f;
    };
    CHECK(near(SwatchColor::rgb(2, -1, 0.5f).toSrgb(), {1, 0, 0.5f}));
    CHECK(near(SwatchColor::hsb(120, 1, 1).toSrgb(), {0, 1, 0}));
    CHECK(near(SwatchColor::hsb(-60, 1, 1).toSrgb(), {1, 0, 1}));
    CHECK(near(SwatchColor::gray(0.25f).toSrgb(), {0.75f, 0.75f, 0.75f}));
    CHECK(near(SwatchColor::lab(100, 0, 0).toSrgb(), {1, 1, 1}));
    CHECK(near(SwatchColor::book(3, {}).toSrgb(), {0, 0, 0}));
    const auto k = SwatchColor::cmyk(0, 0, 0, 1).toSrgb();
    CHECK(k[0] < 0.3f && k[1] < 0.3f && k[2] < 0.3f);
}

// Nuancier par défaut de PhotoCraft : 46 couleurs en cinq groupes
static void testDefaultSwatches()
{
    const auto d = defaultSwatches();
    CHECK(d.size() == 5 && countSwatches(d) == 46);
    CHECK(d[0].entries.front().name == "Noir" && d[0].entries.back().name == "Blanc" && d[0].entries[1].name == "Gris 90 %");
    CHECK(d[1].entries[1].name == "Jaune RVB" && d[1].entries[1].color == SwatchColor::rgb(1, 1, 0));
    CHECK(d[2].entries[0].name == "Rouge pastel" && d[3].entries[0].name == "Rouge" && d[4].entries[3].name == "Jaune-vert foncé");
    CHECK(rgb8Of(d[3].entries[7].color) == (std::array<int, 3>{40, 100, 230}));
}

int main()
{
    testArtboardSelectionRules();
    testTranslate();
    testMeasurementLog();
    testMeasureFeatures();
    testMeasureShapes();
    testColorLookupExport();
    testFlatImageFiles();
    testFlatImageDocument();
    testPathsToIllustrator();
    testStackStats();
    testMergeVisible();
    testExactMerge();
    testAutoLevels();
    testStrokeBand();
    testMatting();
    testDeselectLayers();
    testRefineEdge();
    testReverseLayers();
    testApplyImage();
    testColorRange();
    testOilPaint();
    testExtrude();
    testReduceNoise();
    testLensFlare();
    testShapeBlur();
    testLightingEffects();
    testBlurGallery();
    testLensBlur();
    testFilterReach();
    testExactFilters();
    testTrap();
    testContentAwareFillWorkspace();
    testMatchFont();
    testVariables();
    testExactFilterModes();
    testExactRetouch();
    testExactClipMatteSeams();
    testExactPatterns();
    testExactPatternLayers();
    testExactSmartObjects();
    testExactStacks();
    testDisplace();
    testHistoryAmend();
    testPaths();
    testPolygonBoxAndArrowOutline();
    testShapesAndVectorMasks();
    testLiveShapes();
    testShapeRefusal();
    testShapeLibrary();
    testTextLayers();
    testTextNamesAndScale();
    testTextRanges();
    testObjectSelection();
    testChooseObject();
    testSubjectSharpness();
    testSlices();
    testAlign();
    testGuides();
    testLayerStyles();
    testGlowDetails();
    testGradientOverlayLayout();
    testReducedPatterns();
    testLayerStyleMeasures();
    testStyleTiles();
    testActionsModel();
    testSwatchAcoRoundTrip();
    testSwatchAseGroups();
    testSwatchPaintsSkipped();
    testSwatchAct();
    testSwatchGplCss();
    testSwatchSniff();
    testSwatchToSrgb();
    testDefaultSwatches();
    testStyleLayers();
    testPatternPhase();
    testPatternOverlaySampling();
    testStylePresets();
    testAsl();
    testGrd();
    testChannelsByMode();
    testChannels();
    testResizeFilters();
    testResizeCanvas();
    testLiftPixels();
    testPerspectiveCrop();
    testProjectedLayer();
    testWarp();
    testScanCrop();
    testSeamCarve();
    testGif();
    testPrintLayout();
    testFileInfo();
    testPngText();
    testLayerCss();
    testDuplicateAndGroup();
    testToolbarPreset();
    testLayerSvg();
    testShapesInFrench();
    testFitSize();
    testHistoryDropFrom();
    testBakePath();
    testRenderArt();
    testPatternStampOptions();
    testRetouchVisible();
    testMixer();
    testSelectionBrush();
    testArtHistory();
    testMagnetic();
    testTiles();
    testBlend();
    testBlendModes();
    testDarkerLighterLevels();
    testColorCompareTies();
    testFadeSelection();
    testSelectModify();
    testWandRegion();
    testPencilAndBlock();
    testAdjustments();
    testShadowsHighlights();
    testAdjustmentLayers();
    testFillTransparency();
    testFillLayers();
    testSelectionCoverage();
    testClipGroupRules();
    testClipping();
    testClippedGroups();
    testAdvancedBlending();
    testTurnAdjustmentMask();
    testGradientBake();
    testCurvesPencil();
    testShapeStroke();
    testGradientToolRules();
    testPencilTips();
    testHardEllipseTip();
    testBrushKeySteps();
    testSmallDabsAndDither();
    testBackgroundEraserRules();
    testBrushDynamics();
    testSmoothing();
    testSmoothingPerSampleAndCorners();
    testBrushPresets();
    testSymmetry();
    testSampledTip();
    testLiquify();
    testFocusArea();
    testSelectSky();
    testExif();
    testWrapMove();
    testLensCorrection();
    testPressureOpacity();
    testPathAlignArrange();
    testAutoBlackWhite();
    testReplaceColorSamples();
    testPointPickers();
    testFillOpacity();
    testFilters();
    testRetouch();
    testBrushAndHistory();
    testLayers();
    testMovedLayers();
    testSelection();
    testFileFormat();
    testColor();
    testNativePixels();
    testCoverageDepth();
    testCompositeNative();
    testGreyedModes();
    testExactAdjustments();
    testExactGeometry();
    testExactPaint();
    testExactMasks();
    testColorModes();
    testModeLayerColors();
    testSwatchInk();
    testColorSettings();
    testDisplayColor();
    testFills();
    testPyramid();
    testGeometry();
    testProjection();
    testTransform();
    testLayerMasks();
    testMaskDensityFeather();
    testLocks();
    testHeal();
    testInpaint();
    testRemoveStrokes();
    testContentMove();
    testScripts();
    testHistogram();
    testReadout();
    testGradientPresets();
    testPatterns();
    testQuickSelect();
    testGroups();
    testHistoryLimit();
    testBackground();
    testPlugins();
    testSmartReplaceFit();
    testFilterFactory();
    testAdjustmentBrush();
    testFrameFit();
    testAutoNest();
    testBendPath();
    testCropFrame();
    testSoftObjectEdge();
    testFrames();
    testSmartObjects();
    testSmartFilters();
    testConvertKeepsOpacity();
    testConvertToLayersDropsTransform();
    testFilterGallery();
    testPuppetWarp();
    testPuppetThinShapes();
    testPerspectiveWarp();
    testArtboards();
    testArtboardAndFrameCommands();
    testArtboardExport();
    testPdf();
    testLayerComps();
    testTextStyles();
    testPsdFixtures();
    testPsdModes();
    testPsdLayers();
    testPsdUnknownBlocks();
    testPsdDamaged();
    testPsdEngineAndDescriptors();
    testPsdSmartFilters();
    testBeautyRetouch();
    testPanorama();
    testDirectAndFocusStack();
    testAutoAlign();
    testAutoBlend();
    testPhotomerge();
    if (failures) {
        std::printf("%d échec(s)\n", failures);
        return 1;
    }
    std::printf("core_test : tout passe\n");
    return 0;
}

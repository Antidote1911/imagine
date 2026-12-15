// Tests du cœur (sans Qt) : tuiles, fusion, pinceau, historique, calques déplacés, sélection, format de fichier, remplissages, pyramide
// d'affichage, géométrie.
#include "core/smartobject.h"
#include "core/translate.h"
#include "core/plugin.h"
#include "core/json.h"
#include "wasmbuilder.h"
#include "ffbuilder.h"
#include "core/filterfactory.h"
#include "core/artboard.h"
#include "core/frame.h"
#include "core/pdfexport.h"
#include "core/layercomps.h"
#include "core/actions.h"
#include <chrono>
#include <filesystem>
#include <fstream>
#include "core/lutexport.h"
#include "core/pathexport.h"
#include "core/stack.h"
#include "core/renderart.h"
#include "core/stylepresets.h"
#include "core/align.h"
#include "core/guides.h"
#include "core/heal.h"
#include "core/inpaint.h"
#include "core/histogram.h"
#include "core/gradientpresets.h"
#include "core/pattern.h"
#include "core/arthistory.h"
#include "core/magnetic.h"
#include "core/mixer.h"
#include "core/perspective.h"
#include "core/warp.h"
#include "core/scancrop.h"
#include "core/seamcarve.h"
#include "core/gif.h"
#include "core/printlayout.h"
#include "core/pngtext.h"
#include "core/layercss.h"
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
#include "core/perspectivewarp.h"
#include "core/retouch.h"
#include "core/fill.h"
#include "core/fill.h"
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
#include "core/lens.h"
#include "core/liquify.h"
#include "core/proof.h"

#include <clocale>
#include <cmath>
#include <numbers>
#include <cstring>
#include <cstdio>
#include <functional>
#include <cstdlib>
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

static void testProof()
{
    using K = ProofKind;
    // Plaques : chaque encre seule, en noir sur blanc ; le rouge pur n'a ni cyan ni noir, tout le magenta et le jaune
    CHECK((proofColor(K::CyanPlate, 255, 0, 0) == std::array<uint8_t, 3>{255, 255, 255}));
    CHECK((proofColor(K::MagentaPlate, 255, 0, 0) == std::array<uint8_t, 3>{0, 0, 0}));
    CHECK((proofColor(K::BlackPlate, 0, 0, 0) == std::array<uint8_t, 3>{0, 0, 0}));
    CHECK((proofColor(K::BlackPlate, 128, 128, 128) == std::array<uint8_t, 3>{128, 128, 128}));
    CHECK((proofColor(K::CmyPlate, 128, 128, 128) == std::array<uint8_t, 3>{255, 255, 255})); // un gris n'est que du noir
    // sRGB, moniteur, CMJN de travail par la séparation simple : rien ne change
    for (const K k : {K::WorkingCmyk, K::InternetSrgb, K::MonitorRgb}) CHECK((proofColor(k, 12, 200, 99) == std::array<uint8_t, 3>{12, 200, 99}));
    // Gamma 1,8 : les tons moyens s'éclaircissent, le noir et le blanc restent
    CHECK(proofColor(K::LegacyMacRgb, 128, 128, 128)[0] > 140);
    CHECK((proofColor(K::LegacyMacRgb, 0, 0, 0) == std::array<uint8_t, 3>{0, 0, 0}));
    CHECK(proofColor(K::LegacyMacRgb, 255, 255, 255)[0] == 255);
    // Daltonisme : le rouge et le vert purs se rapprochent ; le gris reste gris
    const auto pr = proofColor(K::Protanopia, 255, 0, 0), pg = proofColor(K::Protanopia, 0, 255, 0);
    CHECK(std::abs(int(pr[0]) - int(pr[1])) < 60 && std::abs(int(pg[0]) - int(pg[1])) < 60);
    const auto dg = proofColor(K::Deuteranopia, 128, 128, 128);
    CHECK(std::abs(int(dg[0]) - int(dg[2])) <= 3 && std::abs(int(dg[1]) - 128) <= 4);
    // Pixels prémultipliés : l'alpha reste, la couleur suit la règle
    uint8_t px[8] = {128, 0, 0, 128, 0, 0, 0, 0};
    proofPixels(K::MagentaPlate, px, 2, 1, 8);
    CHECK(px[3] == 128 && px[0] == 0 && px[1] == 0 && px[4] == 0 && px[7] == 0);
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
    BrushSettings b = pickPreset(presets[1], current);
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
    // Avec horodatage : 10 % (tau 43 ms) puis 50 % (tau 173 ms) : 19 px et 78 px de retard après 200 px en 40 pas de 10 ms
    const auto timed = [](float amount) {
        Smoother sm({.amount = amount}, 1.0);
        std::vector<SmoothPoint> out;
        for (int i = 0; i <= 40; ++i) sm.push({100.0 + i * 5.0, 100, 1, i * 10.0}, out);
        return 300 - out.back().x;
    };
    CHECK(std::abs(timed(0.1f) - 19) < 3 && std::abs(timed(0.5f) - 78) < 6);
    // Le pointeur arrêté : le pinceau rattrape avec le temps
    Smoother sm({.amount = 0.5f}, 1.0);
    std::vector<SmoothPoint> out;
    sm.push({0, 0, 1, 0}, out);
    sm.push({100, 0, 1, 10}, out);
    CHECK(sm.lagging());
    for (int i = 2; i < 300; ++i) sm.push({100, 0, 1, i * 10.0}, out);
    CHECK(!sm.lagging() && out.back().x > 99.9);
}

static void testBrushDynamics()
{
    // Pointe elliptique : arrondi 25 %, angle 0 (axe long horizontal) ; puis 90° (axe long vertical)
    {
        Plane layer;
        BrushSettings b;
        b.size = 40;
        b.hardness = 1;
        b.roundness = 0.25f;
        BrushStroke stroke(layer, b, {255, 0, 0, 255}, false, {0, 0, 100, 100});
        stroke.begin(50, 50, 1);
        CHECK(layer.pixels.pixel(66, 50).a == 255 && layer.pixels.pixel(50, 56).a == 0 && layer.pixels.pixel(50, 53).a == 255);
        Plane turned;
        b.angle = 90;
        BrushStroke t(turned, b, {255, 0, 0, 255}, false, {0, 0, 100, 100});
        t.begin(50, 50, 1);
        CHECK(turned.pixels.pixel(50, 66).a == 255 && turned.pixels.pixel(56, 50).a == 0);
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
    CHECK(g.pixelAt(150, 10).r >= 127 && g.pixelAt(150, 10).r <= 129);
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
    // La sélection est rééchantillonnée aussi ; son bord est adouci sur un ou deux pixels
    CHECK(d.selection().at(97, 75) == 255 && d.selection().at(102, 75) == 0 && d.selection().bounds().h == 150);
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
    CHECK((maskGray({255, 0, 0, 255}) == Rgba8{76, 76, 76, 255}) && (maskGray(white) == white));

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
    }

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
    // Maximum : un point blanc devient un carré de 3 × 3 (Équerrage) ou une croix (Arrondi, rayon 1)
    FloatImage mx = flat(7, 7, 0, 0, 0);
    mx[(3 * 7 + 3) * 4] = 1;
    FloatImage mr = mx;
    img::minMax(mx, 7, 7, 1, true, false);
    CHECK(mx[(2 * 7 + 2) * 4] == 1 && mx[(4 * 7 + 4) * 4] == 1 && mx[(1 * 7 + 3) * 4] == 0);
    img::minMax(mr, 7, 7, 1, true, true);
    CHECK(mr[(2 * 7 + 3) * 4] == 1 && mr[(2 * 7 + 2) * 4] == 0);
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
        CHECK(img::wandRegion(px, 2, 1, 8, 0, 0, 15, false, false, nullptr, nullptr, true).at(1, 0) == 0);
        CHECK(img::wandRegion(px, 2, 1, 8, 0, 0, 20, false, false, nullptr, nullptr, true).at(1, 0) == 255);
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
        // Quantité 50 % : rouge (242 + (26 − 242) × 0,5) × 0,775 = 104, vert et bleu 26 × 0,775 = 20
        CHECK(std::abs(p.r - 104) <= 1 && std::abs(p.g - 20) <= 1);
        CHECK(l.pixels.pixel(2, 2).r == 97 && l.pixels.pixel(20, 20).r == 255);
        // Aucun rouge près du clic : rien
        img::Layer g;
        g.pixels.fillRect({0, 0, 40, 40}, {97, 71, 41, 255});
        CHECK(img::redEye(g, {0, 0, 40, 40}, 20, 20, 50, 50).empty());
        // Rectangle tracé autour de l'œil : recherche limitée au rectangle, quelle que soit la taille de la pupille
        img::Layer big;
        big.pixels.fillRect({0, 0, 400, 200}, {97, 71, 41, 255});
        big.pixels.fillRect({300, 80, 40, 40}, {242, 26, 26, 255});
        CHECK(img::redEye(big, {0, 0, 400, 200}, 0, 0, 1, 50, {}, false, {290, 70, 60, 60}).contains(320, 100));
        CHECK(big.pixels.pixel(320, 100).r < 150);
        // Un rectangle qui ne contient pas de rouge ne fait rien
        CHECK(img::redEye(big, {0, 0, 400, 200}, 0, 0, 100, 50, {}, false, {10, 10, 60, 60}).empty());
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
    CHECK(px[0] == 1 && px[3] == 255);
    l.pixels.readRect({100, 0, 1, 1}, px, 4);
    CHECK(px[0] >= 253);
    // Premier plan vers transparent, inversé : transparent à gauche
    o.stops = st;
    o.reverse = true;
    l = img::Layer{};
    img::fillGradient(l, {0, 0, 101, 1}, {0, 0}, {101, 0}, o, img::Mask{});
    l.pixels.readRect({0, 0, 1, 1}, px, 4);
    CHECK(px[3] <= 3);
    l.pixels.readRect({100, 0, 1, 1}, px, 4);
    CHECK(px[3] >= 252 && std::abs(px[0] - px[3]) <= 1 && px[1] == 0);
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
    for (const double x : {697.0, 698.0}) {
        const Quad q{{{100, 50}, {700, 50}, {x, 384}, {100, 450}}};
        const auto [w, h] = quadFreeSize(q, center);
        CHECK(std::abs(w - std::hypot(x - 100, 66)) < 1e-9 && std::abs(h - 400) < 1e-9); // les plus longs côtés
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
        CHECK(arrow.subpaths.size() == 2 && near(arrow.subpaths[1].knots[1].anchor, 14800, 2600));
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
    // Nom : la première ligne, 30 caractères au plus (sans couper un caractère accentué)
    CHECK(t.layerName() == "Bonjour le monde, voici un trè");
    const std::vector<uint8_t> bytes = encodeText(t);
    const auto back = decodeText(bytes.data(), bytes.size());
    CHECK(back && *back == t);
    CHECK(!decodeText(bytes.data(), bytes.size() - 3));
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

    // Ombre portée par défaut (Produit, 75 %, 120°, distance 5) : décalée de (3, 4) vers le bas à droite
    {
        const Document d = make(defaultEffect(FxKind::DropShadow));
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
        Document d = make(defaultEffect(FxKind::DropShadow));
        d.layer(1).fillOpacity = 0;
        CHECK((pixel(d, 200, 150) == Rgba8{255, 255, 255, 255}));
        CHECK(pixel(d, 302, 150).r < 200);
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

static void testDisplace()
{
    // Carte grise moyenne : rien ne bouge ; carte rouge pleine à 100 % : chaque pixel lit 128 px à droite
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
    img::FloatImage grey(4 * 4, 0.5f);
    img::displace(px, w, h, {0, 0, w, h}, 100, 100, true, false, grey, 2, 2);
    CHECK(std::abs(px[(2 * w + 50) * 4] - orig[(2 * w + 50) * 4]) < 1e-5f);
    img::FloatImage red(4 * 4, 0.5f);
    for (size_t i = 0; i < red.size(); i += 4) red[i] = 1;
    px = orig;
    img::displace(px, w, h, {0, 0, w, h}, 100, 100, true, false, red, 2, 2);
    CHECK(std::abs(px[(2 * w + 50) * 4] - orig[(2 * w + 178) * 4]) < 1e-4f);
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
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::Variance) - 0.01f) < 1e-6f); // de population
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::StandardDeviation) - 0.1f) < 1e-6f);
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::Range) - 0.2f) < 1e-6f);
    CHECK(std::abs(v({0.2f, 0.4f}, StackStat::Summation) - 0.6f) < 1e-6f);
    CHECK(v({0.5f, 0.5f}, StackStat::Skewness) == 0.5f); // symétrique
    CHECK(v({0.5f, 0.5f}, StackStat::Kurtosis) == 0.0f);
    CHECK(std::abs(v({0.0f, 1.0f}, StackStat::Kurtosis) - 0.1f) < 1e-6f); // 1 / 10
    CHECK(v({0.0f, 1.0f}, StackStat::Entropy) == 1.0f); // deux valeurs distinctes sur deux
    CHECK(v({0.3f, 0.3f}, StackStat::Entropy) == 0.0f);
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
    const std::string ai = img::pathsToIllustrator({&tri, &curve}, "a(b)", 144, 72, 144);
    CHECK(ai.starts_with("%!PS-Adobe-2.0 EPSF-1.2\n"));
    CHECK(ai.find("%%Title: (a_b_)\n") != std::string::npos);
    CHECK(ai.find("%%BoundingBox: 0 0 72 36\n") != std::string::npos);
    CHECK(ai.find("%%HiResBoundingBox: 0 0 72.0000 36.0000\n") != std::string::npos);
    // Triangle : y vers le haut, fermé (n), segments droits vers des sommets (L)
    CHECK(ai.find("0.0000 36.0000 m\n72.0000 36.0000 L\n0.0000 0.0000 L\n0.0000 36.0000 L\nn\n") != std::string::npos);
    // Courbe : soustraction, segment courbe vers un point lisse (c), ouverte (N)
    CHECK(ai.find("%AI3_Note:<< /operation /subtract >>\n1 XR\n0.0000 0.0000 m\n36.0000 0.0000 72.0000 18.0000 72.0000 36.0000 c\nN\n") != std::string::npos);
    CHECK(ai.ends_with("%%PageTrailer\n%%Trailer\n%%EOF\n"));
    // Limites du document : le cadre seul
    CHECK(img::pathsToIllustrator({}, "x", 144, 72, 144).find("%Adobe_Photoshop_Path_Begin") == std::string::npos);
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
    // Test de PhotoCraft : un carré de 10 × 10 et une ligne diagonale de 5 pixels (un élément 8-connexe)
    const int w = 30, h = 20;
    std::vector<bool> mask(size_t(w) * h, false);
    for (int y = 2; y < 12; ++y)
        for (int x = 2; x < 12; ++x) mask[size_t(y) * w + x] = true;
    for (int i = 0; i < 5; ++i) mask[size_t(5 + i) * w + 20 + i] = true;
    std::vector<float> gray(size_t(w) * h);
    for (size_t i = 0; i < gray.size(); ++i) gray[i] = i % 2 == 0 ? 0.f : 1.f;
    const auto f = measureFeatures(mask, gray, w, h, 100, 200);
    CHECK(f.size() == 2);
    CHECK(f[0].area == 100);
    CHECK((f[0].bounds == Rect{102, 202, 10, 10}));
    // Bords droits exacts, coins coupés de √½ : 4·9 + 4·√½
    CHECK(std::abs(f[0].perimeter - (36 + 4 * std::numbers::sqrt2 / 2)) < 1e-9);
    CHECK(f[0].circularity() > 0.75 && f[0].circularity() < 0.9);
    CHECK(f[0].grayMin == 0 && f[0].grayMax == 255);
    CHECK(std::abs(f[0].grayMean - 127.5) < 3);
    uint64_t total = 0;
    for (uint64_t v : f[0].histogram) total += v;
    CHECK(total == 100);
    CHECK(f[1].area == 5);
    // Un disque : circularité proche de 1 (≈ 0,89 en numérique, comme ImageJ)
    const int n = 101;
    std::vector<bool> disc(size_t(n) * n);
    for (int i = 0; i < n * n; ++i) disc[size_t(i)] = std::hypot(i % n - 50.0, i / n - 50.0) <= 40;
    const auto d = measureFeatures(disc, std::vector<float>(size_t(n) * n, 0.5f), n, n, 0, 0);
    CHECK(d.size() == 1);
    CHECK(d[0].circularity() > 0.85);
    CHECK(std::abs(d[0].perimeter / (2 * std::numbers::pi * 40) - 1) < 0.08);
    CHECK(std::abs(d[0].grayMedian - 127.5) < 0.1);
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

static void testMeasurementLog()
{
    Document doc(64, 48);
    doc.addLayer("Calque 1");
    MeasurementLog log;
    // Sans sélection, ni règle, ni comptage : tout le document
    CHECK(log.record(doc, "doc", "2026-12-11T10:00:00", {}).empty());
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
    CHECK(std::get<double>(log.rows[2].values.at(DataPoint::Width)) == 5);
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
    CHECK(some.record(doc, "doc", "t", {}).empty());
    CHECK(some.rows[0].values.size() == 2);
    CHECK((some.columns() == std::vector<DataPoint>{DataPoint::Area, DataPoint::Perimeter}));
    // CSV : titres de Photoshop, formules neutralisées
    MeasurementLog evil;
    evil.dataPoints.fill(false);
    evil.dataPoints[size_t(DataPoint::Document)] = evil.dataPoints[size_t(DataPoint::Count)] = true;
    CHECK(evil.record(doc, "=SUM(A1)", "t", {}).empty());
    CHECK(evil.csv() == "Document,Nombre\n'=SUM(A1),1\n");
    MeasurementLog neg;
    neg.dataPoints.fill(false);
    neg.dataPoints[size_t(DataPoint::Document)] = true;
    CHECK(neg.record(doc, "-12.5", "t", {}).empty() && neg.csv() == "Document\n-12.5\n");
    CHECK(neg.record(doc, "a,b", "t", {}).empty() && neg.csv({neg.rows.back().id}) == "Document\n\"a,b\"\n");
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
    CHECK(bar && bar->x == 12 && bar->w == 200 && bar->h == 3 && bar->y == 400 - 12 - 3 - 15);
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

int main()
{
    testTranslate();
    testMeasurementLog();
    testMeasureFeatures();
    testColorLookupExport();
    testPathsToIllustrator();
    testStackStats();
    testMergeVisible();
    testAutoLevels();
    testStrokeBand();
    testMatting();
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
    testDisplace();
    testHistoryAmend();
    testPaths();
    testShapesAndVectorMasks();
    testShapeLibrary();
    testTextLayers();
    testObjectSelection();
    testSlices();
    testAlign();
    testGuides();
    testLayerStyles();
    testStyleTiles();
    testActionsModel();
    testStyleLayers();
    testStylePresets();
    testChannels();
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
    testShapesInFrench();
    testFitSize();
    testHistoryDropFrom();
    testBakePath();
    testRenderArt();
    testMixer();
    testSelectionBrush();
    testArtHistory();
    testMagnetic();
    testTiles();
    testBlend();
    testBlendModes();
    testSelectModify();
    testWandRegion();
    testPencilAndBlock();
    testAdjustments();
    testShadowsHighlights();
    testAdjustmentLayers();
    testFillLayers();
    testClipping();
    testAdvancedBlending();
    testTurnAdjustmentMask();
    testGradientBake();
    testCurvesPencil();
    testShapeStroke();
    testBrushDynamics();
    testSmoothing();
    testBrushPresets();
    testSymmetry();
    testSampledTip();
    testLiquify();
    testFocusArea();
    testSelectSky();
    testProof();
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
    testFills();
    testPyramid();
    testGeometry();
    testTransform();
    testLayerMasks();
    testMaskDensityFeather();
    testLocks();
    testHeal();
    testInpaint();
    testScripts();
    testHistogram();
    testGradientPresets();
    testPatterns();
    testQuickSelect();
    testGroups();
    testHistoryLimit();
    testBackground();
    testPlugins();
    testFilterFactory();
    testAdjustmentBrush();
    testFrames();
    testSmartObjects();
    testSmartFilters();
    testFilterGallery();
    testPuppetWarp();
    testPerspectiveWarp();
    testArtboards();
    testArtboardAndFrameCommands();
    testArtboardExport();
    testLayerComps();
    testTextStyles();
    testBeautyRetouch();
    if (failures) {
        std::printf("%d échec(s)\n", failures);
        return 1;
    }
    std::printf("core_test : tout passe\n");
    return 0;
}

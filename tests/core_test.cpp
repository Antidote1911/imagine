// Tests du cœur (sans Qt) : tuiles, fusion, pinceau, historique, calques déplacés, sélection, format de fichier, remplissages, pyramide
// d'affichage, géométrie.
#include "core/brush.h"
#include "core/document.h"
#include "core/fileformat.h"
#include "core/fill.h"
#include "core/geometry.h"
#include "core/layermask.h"
#include "core/transform.h"
#include "core/history.h"
#include "core/pyramid.h"

#include <cmath>
#include <cstdio>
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
    // Agrandissement bicubique : intérieur plein, bord adouci sur le dernier pixel
    const Layer smooth = transformedLayer(l, Affine{2, 0, 0, 2, 0, 0}, Resample::Bicubic);
    CHECK(((pixel(smooth, 60, 70) == red) && pixel(smooth, 98, 70).a == 255 && pixel(smooth, 99, 70).a < 255 && pixel(smooth, 101, 70).a == 0));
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

int main()
{
    testTiles();
    testBlend();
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
    testLocks();
    testGroups();
    testHistoryLimit();
    testBackground();
    if (failures) {
        std::printf("%d échec(s)\n", failures);
        return 1;
    }
    std::printf("core_test : tout passe\n");
    return 0;
}

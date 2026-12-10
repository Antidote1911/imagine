// Tests du cœur (sans Qt) : tuiles, fusion, pinceau, historique.
#include "core/brush.h"
#include "core/document.h"
#include "core/history.h"

#include <cstdio>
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
    TileBuffer a(600, 300);
    CHECK(a.tilesX() == 3 && a.tilesY() == 2);
    CHECK(a.allocatedTiles() == 0);
    a.fill({255, 255, 255, 255});
    TileBuffer b = a; // copie légère
    b.writable(0, 0).at(5, 5)[0] = 10;
    CHECK(a.pixel(5, 5).r == 255); // l'original n'a pas bougé
    CHECK(b.pixel(5, 5).r == 10);
    CHECK(a.tile(1, 0) == b.tile(1, 0)); // tuiles intactes toujours partagées

    // Aller-retour d'un rectangle à cheval sur quatre tuiles
    std::vector<uint8_t> in(20 * 20 * 4), out(20 * 20 * 4);
    for (size_t i = 0; i < in.size(); ++i) in[i] = static_cast<uint8_t>(i * 7);
    TileBuffer c(600, 600);
    c.writeRect({250, 250, 20, 20}, in.data(), 80);
    c.readRect({250, 250, 20, 20}, out.data(), 80);
    CHECK(in == out);
    CHECK(c.allocatedTiles() == 4);
}

static void testBlend()
{
    Document d(64, 64);
    d.addLayer("fond");
    d.layer(0).pixels.fill({255, 255, 255, 255});
    d.addLayer("rouge");
    d.layer(1).pixels.fill({255, 0, 0, 255});
    CHECK((compositeAt(d, 3, 3) == Rgba8{255, 0, 0, 255}));

    d.layer(1).opacity = 128;
    const Rgba8 half = compositeAt(d, 3, 3);
    CHECK(half.r == 255 && half.g == 127 && half.a == 255);

    d.layer(1).opacity = 255;
    d.layer(1).blend = BlendMode::Multiply;
    d.layer(0).pixels.fill({128, 128, 128, 255});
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
    d.layer(0).pixels.fill({255, 255, 255, 255});
    d.addLayer("dessin");
    History h;
    h.reset(d, "Nouveau");

    BrushSettings s;
    s.size = 20;
    s.hardness = 1;
    {
        BrushStroke stroke(*d.activeLayer(), s, {0, 0, 255, 255}, false);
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
        BrushStroke stroke(*d.activeLayer(), s, {255, 0, 0, 255}, false);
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
        BrushStroke stroke(*d.activeLayer(), s, {}, true);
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

int main()
{
    testTiles();
    testBlend();
    testBrushAndHistory();
    testLayers();
    if (failures) {
        std::printf("%d échec(s)\n", failures);
        return 1;
    }
    std::printf("core_test : tout passe\n");
    return 0;
}

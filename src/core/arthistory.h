// Outil Forme d'historique artistique (règles de PhotoCraft, crates/algo/src/art_history.rs) : l'appui fait partir une
// rafale de traits dans le cercle de la Zone, puis chaque point posé le long du chemin en fait partir un. Un trait est une
// suite de touches qui longe les lignes de niveau de la luminosité de l'état source, dans une seule couleur : celle de la
// source, moyennée autour de son départ. Le Style règle la longueur et la forme des traits ; la Tolérance retient un trait
// qui part d'un endroit encore proche de la source.
#pragma once

#include "brushtip.h"
#include "layer.h"
#include "mask.h"
#include "pixelsource.h"

#include <array>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <vector>

namespace img {

// Les styles de Photoshop dans l’ordre du menu.
enum class ArtStyle { TightShort, TightMedium, TightLong, LooseMedium, LooseLong, Dab, TightCurl, TightCurlLong, LooseCurl, LooseCurlLong };

struct ArtDab {
    float x = 0, y = 0, theta = 0, radius = 0, pressure = 1;
};

struct ArtHistorySettings {
    float size = 20;      // diamètre de la forme
    float hardness = 0;   // 0..1
    float opacity = 1;    // 0..1
    float area = 50;      // Zone, 0 à 500 px
    float tolerance = 0;  // 0..1
    ArtStyle style = ArtStyle::TightShort;
    uint32_t seed = 0xA7B157E0u;
    bool pressureSize = false, pressureOpacity = false;
    BlendMode mode = BlendMode::Normal;
    bool white = false; // toutes les couches de couleur d'un calque : la Tolérance accepte aussi un départ proche du blanc
    bool gray = false; // masque ou couche alpha : une seule composante compte dans la Tolérance
    // La pointe des touches (PhotoCraft #31944) ; elle garde son angle le long du trait
    float roundness = 1, angle = 0; // 0,01..1 ; degrés, sens inverse des aiguilles d'une montre
    bool flipX = false, flipY = false;
    std::shared_ptr<const BrushTip> tip; // pointe échantillonnée ; nulle : calculée
    // Pas entre les touches d'un trait, en part de la largeur dont il se compte (le petit axe d'une pointe aplatie, ou 1 ;
    // PhotoCraft #31192)
    float spacing = 0.25f, across = 1;
    bool operator==(const ArtHistorySettings&) const = default;
};

struct ArtPoint {
    float x = 0, y = 0, pressure = 1;
};

// Un trait produit : ses touches sont dabs[first … first + len[, sa couleur est la moyenne de la source autour de start,
// d'étalement sigma
struct ArtStroke {
    float x = 0, y = 0;
    size_t first = 0, len = 0;
    float sigma = 0;
};
struct ArtStrokes {
    std::vector<ArtDab> dabs;
    std::vector<ArtStroke> strokes;
};
// Luminosité de la source en un point du document ; rien hors de la zone de travail
using ArtLight = std::function<std::optional<float>(float x, float y)>;

// Longueur d'un trait, du centre de sa première touche à celui de la dernière, avec une pointe de size pixels
float artStrokeLength(float size, ArtStyle style);
// Nombre de traits que l'appui fait partir
int artBurstCount(float size, float area, ArtStyle style);

// Écart entre deux points posés le long du chemin
float artSpacing(float size, float area, ArtStyle style);

// L'appui maintenu (PhotoCraft, retouch_ui.rs, #12625, #18332) : de nouveaux traits partent sans cesse dans le cercle de la
// Zone, autour du pointeur, un toutes les 16 ms ; dès que le pointeur a quitté le point de l'appui, dix fois plus souvent,
// arrêté ou non, jusqu'au relâchement. Un appui de moins de 200 ms est un clic. La suite R2 répartit les départs, et une Zone
// de 0 n'en a pas. Les départs s'arrêtent avant qu'un geste dépasse 4 096 points ou touches.
class ArtHold {
public:
    ArtHold(ArtPoint press, double ms, float area, float spacing);
    // Le pointeur est en p à l'heure ms (la même place : le temps passe) ; out reçoit les points du chemin à suivre
    void advance(ArtPoint p, double ms, std::vector<ArtPoint>& out);
    ArtPoint last() const { return at_; }

private:
    bool take(ArtPoint p); // de la place pour ce départ
    ArtPoint press_, at_, end_; // appui, point tenu, bout du chemin
    double radius_, spacing_, since_, dabs_ = 1;
    std::optional<double> movedAt_;
    int startsHere_ = 0, fast_ = 0, starts_ = 0, points_ = 1;
    bool full_ = false;
};

// Marche le long du chemin : un point tous les spacing pixels, dispersé et orienté selon le Style
class ArtWalker {
public:
    explicit ArtWalker(const ArtHistorySettings& s);
    // Le premier point ; son orientation est celle du premier mouvement, que rien n'attend
    ArtDab begin(ArtPoint p);
    void add(ArtPoint p, std::vector<ArtDab>& out);

private:
    ArtDab pose(float x, float y, float tx, float ty, float pressure);
    float size_, scatter_, curl_, spacing_, radius_;
    uint32_t seed_, index_ = 0;
    ArtPoint last_;
    float carry_ = 0;
};

// Générateur de traits de PhotoCraft (#18336) : mêmes points, mêmes traits
class ArtGenerator {
public:
    ArtGenerator(const ArtHistorySettings& s, ArtLight light);
    void begin(ArtPoint p, ArtStrokes& out); // la rafale de l'appui
    void add(ArtPoint p, ArtStrokes& out);   // un trait par point posé jusqu'à p

private:
    float dabStep() const; // écart des touches d'un appui entier
    void trace(uint32_t idx, float x, float y, std::array<float, 2> heading, std::array<float, 2> fallback, float pressure, ArtStrokes& out);
    ArtHistorySettings s_;
    ArtLight light_;
    ArtWalker walk_;
    float turnSign_ = 1;
    uint32_t anchors_ = 1;
};

// Points posés le long du chemin, sans peindre : sert aux essais
std::vector<ArtDab> placeArtDabs(const std::vector<PointF>& points, const ArtHistorySettings& s);

// Un geste en cours : l'appui et chaque mouvement peignent aussitôt leurs traits (un trait voit les précédents)
class ArtHistoryStroke {
public:
    ArtHistoryStroke(Plane& target, Plane source, ArtHistorySettings s, Rect bounds, const Mask& selection, bool lockTransparency);
    ArtHistoryStroke(const ArtHistoryStroke&) = delete;
    ArtHistoryStroke& operator=(const ArtHistoryStroke&) = delete;
    Rect begin(float x, float y, float pressure = 1);
    Rect add(float x, float y, float pressure = 1);
    Rect dirty() const { return dirty_; }

private:
    using Pixel = std::array<float, 5>;
    struct Painted {
        std::span<const ArtDab> dabs;
        Pixel colour; // 8 bits : prémultipliée ; document exact : couches droites, puis alpha
        Rect box;
    };
    Rect paint(const ArtStrokes& g);
    Rect paint(std::span<const Painted> strokes);
    bool sourceAt(int x, int y, Pixel& px) const; // couches droites et alpha ; faux hors de la zone de travail
    bool heldBack(const ArtDab& start) const;     // la Tolérance retient le trait qui part de là
    std::optional<Pixel> colourOf(const ArtStroke& s) const;
    std::optional<float> lightAt(float x, float y) const;
    Rect dabBox(const ArtDab& d) const;
    void coverDab(const ArtDab& d, Rect box, float* cover) const; // ajoute la touche à la couverture du trait
    void compose(const Painted& s, float strength, int y, int from, int to, float* cover, float* p, uint8_t* touched) const;

    Plane& target_;
    Plane source_;
    ArtHistorySettings s_;
    Rect bounds_;
    const Mask& selection_;
    bool lock_;
    std::shared_ptr<const DocumentColor> color_; // valeurs exactes du document, nul en RVB 8 bits
    size_t alpha_ = 3;                           // place de l'alpha dans un pixel
    PixelSource read_;                           // la source, dans les valeurs du document peint
    ArtGenerator generator_;
    bool started_ = false;
    Rect dirty_{};
};

} // namespace img

// Le document Affinity en un modèle neutre (craft-libs crates/affinity : model.rs, geometry.rs, shapes.rs, paint.rs, raster.rs,
// text.rs) : pages, plans de travail, calques, groupes, courbes, formes, textes, images et masques, les transformations
// composées jusqu'aux pixels du document. Ce qui n'est pas lu, ou seulement approché, est dit dans warnings.
#pragma once

#include "adjust.h"
#include "affinityfile.h"

#include <map>
#include <memory>
#include <set>

namespace img::affinity {

struct Point {
    double x = 0, y = 0;
    bool operator==(const Point&) const = default;
};

struct Box {
    double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
    std::array<Point, 4> corners() const { return {Point{x0, y0}, {x1, y0}, {x1, y1}, {x0, y1}}; }
    void add(const Box& b);
};

// x' = a·x + c·y + e, y' = b·x + d·y + f
struct Matrix {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    Matrix then(const Matrix& outer) const; // celle-ci d'abord, puis outer
    Point apply(Point p) const { return {a * p.x + c * p.y + e, b * p.x + d * p.y + f}; }
    double scale() const; // moyenne géométrique des échelles : ce que grossit un contour ou un corps
    bool finite() const;
    std::optional<Matrix> inverted() const;
    bool operator==(const Matrix&) const = default;
};

struct Contour {
    Point start;
    std::vector<std::array<Point, 3>> segments; // deux tangentes et l'arrivée
    bool closed = false;
};

struct Outline {
    std::vector<Contour> contours;
    bool evenOdd = false;
    size_t work() const; // contours et segments
    void transform(const Matrix& m);
};

// Couleur telle que le fichier la garde ; encres et niveaux de 0 à 1, L de 0 à 100
struct Color {
    enum class Model : uint8_t { Rgb, Cmyk, Gray, Lab } model = Model::Gray;
    std::array<double, 4> v{};
    double alpha = 1;
    bool operator==(const Color&) const = default;
};

struct Gradient {
    enum class Kind : uint8_t { Linear, Radial, Conical } kind = Kind::Linear;
    struct Stop {
        double offset = 0;
        Color color;
        double bias = 0.5; // biais du milieu jusqu'à l'arrêt suivant
        double middle() const; // où le mélange est à moitié (0 à 1)
    };
    std::vector<Stop> stops;
    Matrix transform; // de l'espace unité aux pixels du document
};

struct Picture {
    uint32_t width = 0, height = 0;
    bool encoded = false;      // bytes est le fichier d'origine (JPEG, PNG…), sinon des pixels RVBA à alpha droit
    std::vector<uint8_t> bytes;
    Matrix transform;          // de ses pixels à ceux du document
};

// Une image répétée à l'infini
using Paint = std::variant<std::monostate, Color, Gradient, std::shared_ptr<const Picture>>;

struct Stroke {
    Paint paint;
    double width = 0;
    enum class Cap : uint8_t { Butt, Round, Square } cap = Cap::Butt;
    enum class Join : uint8_t { Miter, Round } join = Join::Miter;
    enum class Align : uint8_t { Center, Inside, Outside } align = Align::Center;
    double miterLimit = 4;
    std::vector<double> dashes; // en multiples de l'épaisseur
    double dashOffset = 0;
};

// Mise en forme d'un paragraphe ; longueurs en pixels du document, avant l'échelle du texte
struct Paragraph {
    enum class Align : uint8_t { Left, Center, Right, Justify } align = Align::Left;
    double left = 0, right = 0; // left : toutes les lignes sauf la première
    double first = 0;           // la première ligne, depuis le bord gauche du cadre
    double before = 0, after = 0;
    std::optional<double> leading; // interlignage fixe
    // Interlignage automatique : ce nombre de fois la hauteur de ligne de la police, ou le corps (ofSize)
    double autoLeading = 1;
    bool ofSize = false;
    bool operator==(const Paragraph&) const = default;
};

struct Run {
    std::string text, postscript, family;
    int weight = 400;
    bool italic = false;
    double size = 12;     // pixels du document, avant l'échelle du texte
    double tracking = 0;  // en cadratins
    double across = 1;    // échelle horizontale
    bool underline = false, strikethrough = false, capitals = false;
    std::vector<std::string> features; // fonctions OpenType allumées, ou éteintes avec « - » devant
    std::optional<double> leading;
    Color color;
    bool sameStyle(const Run& o) const;
};

struct Text {
    std::vector<Run> runs;
    using Align = Paragraph::Align;
    Align align = Align::Left; // du premier paragraphe
    std::vector<Paragraph> paragraphs; // un par paragraphe du texte ; le dernier peut manquer s'il est vide
    Point anchor;             // texte artistique : le point d'ancrage de la première ligne de base
    std::optional<Box> frame; // texte en cadre
    double fromTop = 0;       // la part de la hauteur libre du cadre laissée au-dessus du texte : 0 en haut, 0,5 centré, 1 en bas
    // Le texte suit ce tracé (onPath, du départ à la fin, en fractions de sa longueur ; flip : à rebours) ou remplit cette forme
    std::optional<Outline> shape;
    bool onPath = false, flip = false;
    double start = 0, end = 1;
    Matrix transform;
    double typeScale = 1; // ce que grossissent les caractères : celle du calque, ou pour un cadre celle qu'il donne à son texte
};

enum class Blend : uint8_t {
    Normal, PassThrough, Darken, DarkerColor, Multiply, ColorBurn, Lighten, LighterColor, Screen, ColorDodge, Add, Overlay, SoftLight, HardLight,
    VividLight, PinLight, LinearLight, HardMix, Difference, Exclusion, Subtract, Hue, Saturation, Luminosity, Color, Average, Negation, Reflect,
    Glow, Erase
};

// Un effet de calque actif ; longueurs en pixels du document
struct Effect {
    enum class Kind : uint8_t { Shadow, InnerShadow, OuterGlow, InnerGlow, Outline, Bevel, Relief, ColorOverlay, GradientOverlay } kind = Kind::Shadow;
    Blend blend = Blend::Normal;
    double opacity = 1;
    Paint paint;          // sa couleur ou son dégradé ; biseau : les tons clairs (rien : blanc)
    double radius = 0, offset = 0, depth = 0, soften = 0;
    double angle = 0;     // ombres : vers où elles tombent, y vers le bas ; biseau : d'où vient la lumière, y vers le haut (radians)
    double elevation = 0; // radians
    double intensity = 1; // ce par quoi la couverture floue est divisée
    bool knockout = true, center = false, invert = false;
    int style = 0;        // contour : 0 dehors, 1 centré, 2 dedans ; biseau : 0 externe, 1 interne, 2 estampage, 3 oreiller
    Blend shadowBlend = Blend::Multiply;
    double shadowOpacity = 1;
    std::optional<Color> shadowColor;
};

// Un flou ou un bruit posé sur un calque
struct Filter {
    enum class Kind : uint8_t { GaussianBlur, Noise } kind = Kind::GaussianBlur;
    double amount = 0; // rayon en pixels du document, ou intensité de 0 à 1
    bool gaussian = false, monochrome = false;
};

struct Node {
    enum class Kind : uint8_t { Layer, Group, Artboard, Shape, Text, Table, Image, Master, Adjustment, Filter, Unsupported } kind = Kind::Unsupported;
    Tag type = 0;
    std::string name;
    bool visible = true, locked = false;
    double opacity = 1;
    Blend blend = Blend::Normal;
    // Forme et plan de travail ; le cadre d'export d'un plan est celui de son contour
    Outline outline;
    Paint fill;
    std::optional<Stroke> stroke;
    Box board;
    Text text;
    Picture picture;
    std::optional<Outline> mask;
    std::vector<Picture> pixelMasks; // des gris : le blanc montre, le noir et le dehors cachent ; ils se croisent
    std::optional<Gradient> transparency; // l'alpha de ses arrêts rend l'élément transparent
    double fillOpacity = 1;           // celle du fond, sans les contours ni les effets
    std::vector<Effect> effects;
    std::shared_ptr<const Adjustment> adjustment;
    Filter filter;
    bool part = false;                // un fond ou un contour de plus de la forme qui le contient
    std::vector<Node> children;       // du bas vers le haut
};

struct Spread {
    Box bounds;
    std::vector<Box> pages;
    bool transparent = false;
    std::vector<Node> nodes;
};

struct Document {
    double dpi = 72;
    uint16_t format = 0; // 0 et 1 : RVB 8 et 16 bits ; 2 et 3 : gris ; 4 : CMJN 8 ; 5 : Lab 16 ; 9 : RVB 32 bits linéaire
    std::vector<uint8_t> cmykProfile; // le fichier ICC des encres, s'il est incorporé
    std::vector<Spread> spreads;
    std::vector<std::string> warnings; // une ligne par sorte, avec leur nombre
};

// Décode un JPEG ou un PNG en RVBA à alpha droit, seulement s'il a cette taille ; vide sinon
using SourceDecoder = std::function<std::vector<uint8_t>(const std::vector<uint8_t>& file, uint32_t width, uint32_t height)>;

// Lance Error, ou Cancelled (parallel.h)
Document readDocument(Bytes b, const Limits& limits, const SourceDecoder& decode);

// ---------------------------------------------------------------- partagé par les deux parties du lecteur

// Ce que la lecture entière peut encore dépenser : un objet partagé est relié de plusieurs calques, un document incorporé
// se lit avec ce que laisse celui qui le contient
struct Budget {
    size_t nodes = 500'000;
    size_t pixels = size_t(512) << 20;
    size_t chars = size_t(16) << 20;
    size_t work = size_t(1) << 24; // renvois, pages et segments
    size_t nameChars = size_t(16) << 20;
    bool spend(size_t n);
};

class Reader {
public:
    const Stream& s;
    Budget& budget;
    std::map<std::string, size_t> warnings;
    void warn(const char* text);
    void warn(std::string text) { ++warnings[std::move(text)]; }
    // Les objets d'un tableau, ses cases comptées d'abord
    std::vector<ObjId> list(ObjId id, Tag t);
    // affinityshapes.cpp : le contour d'une courbe, d'une forme ou d'un composé, dans l'espace de son calque
    std::optional<Outline> outline(ObjId id, Tag type, const Matrix& world);

protected:
    Reader(const Stream& stream, Budget& left) : s(stream), budget(left) {}
};

std::optional<Outline> shapeOutline(Reader& r, ObjId shape, const Box& b, const Matrix& world);
Contour rectangle(double x0, double y0, double x1, double y1);
// Un coin vivant d'une courbe ; les numéros sont ceux du fichier
struct Rounding {
    enum class Kind : uint8_t { Round = 1, Concave = 2, Straight = 3, Cutout = 4 };
    double radius = 0;
    Kind kind = Kind::Round;
};
// Une ligne brisée aux coins arrondis
Contour fillet(const std::vector<std::pair<Point, Rounding>>& points, bool closed);
Matrix matrixOf(const std::array<double, 6>& xfrm); // rangée par rangée dans le fichier

} // namespace img::affinity

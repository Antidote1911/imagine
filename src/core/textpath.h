// Texte sur un tracé et dans une forme fermée, comme dans Photoshop et PhotoCraft (crates/text/src/warp.rs et area.rs).
// Sur un tracé, le tracé est aplati et mesuré ; chaque glyphe se pose tout entier (tourné, jamais courbé) sur la
// tangente au milieu de sa chasse. Dans une forme, chaque ligne prend les intervalles que la forme laisse libres sur
// toute la hauteur de la ligne, de gauche à droite.
#pragma once

#include "textlayer.h"

namespace img {

// Le tracé d'un texte, mesuré le long de sa course
class PathFrame {
public:
    static std::optional<PathFrame> make(const Subpath& path, double start = 0, std::optional<double> end = {}, bool flip = false);
    static std::optional<PathFrame> of(const TextShape& shape); // rien dans une forme, ou sans longueur

    double length() const { return cum_.back(); }
    double start() const { return start_; }
    bool closed() const { return closed_; }
    // Largeur que prend le texte centré ou aligné à droite : du départ à la fin choisie, dans la limite du tracé
    std::optional<double> range() const;
    // Point du tracé à la longueur s, et sa tangente unitaire. Fermé : on repasse par le départ ; ouvert : tout droit au-delà
    std::pair<PathPoint, PathPoint> at(double s) const;
    // Longueur du point du tracé le plus proche ; near : d'abord sur la branche où l'on était (un glisser aux croisements)
    double project(PathPoint p) const;
    double project(PathPoint p, double near) const;
    double distance(PathPoint p) const;

    // Le texte composé à plat : son bord gauche, et s'il est vertical (la course suit alors les ordonnées)
    void setLayout(double textStart, bool vertical);
    // Partie du texte à plat que le tracé montre
    std::pair<double, double> shown() const;
    // Matrice (comme TextContent::m) d'un glyphe centré en c le long de la ligne ; rien hors du tracé
    std::optional<std::array<double, 6>> place(double c) const;
    PathPoint map(double x, double y) const;          // point du texte à plat → sur le tracé
    PathPoint unmap(PathPoint p, double textEnd) const; // l'inverse, pour un clic : ramené au texte, qui finit à textEnd

private:
    std::vector<PathPoint> points_;
    std::vector<double> cum_;
    double start_ = 0, textStart_ = 0;
    std::optional<double> span_;
    bool closed_ = false, vertical_ = false;
};

// Une forme fermée où coule le texte
class AreaShape {
public:
    using Spans = std::vector<std::pair<double, double>>;
    // Rien si le tracé n'entoure aucune surface. vertical : (y, −x), les colonnes deviennent des rangées
    static std::optional<AreaShape> make(const Path& path, bool vertical = false);
    // Intervalles libres sur toute la bande [y0, y1], d'au moins least de large
    Spans spans(double y0, double y1, double least) const;
    // Première ligne de base à partir de from dont la bande a de la place, et ses intervalles ; rien sous la forme
    std::optional<std::pair<double, Spans>> nextRow(double from, double ascent, double descent, double least) const;
    bool contains(PathPoint p) const;
    const std::array<double, 4>& bounds() const { return bounds_; }

private:
    struct Edge {
        double x0, y0, x1, y1;
    };
    struct Part {
        PathOp op;
        std::vector<Edge> edges;
    };
    Spans inside(const Part& part, double y) const;
    Spans insideAll(double y) const;
    std::vector<Part> parts_;
    FillRule rule_ = FillRule::NonZero;
    std::array<double, 4> bounds_{};
};

// Pose le texte sur un tracé du document, départ à la longueur start, ou dans une forme du document (texte de
// paragraphe, à son cadre). Faux, sans rien changer : tracé sans longueur ou forme sans surface
bool putTextOnPath(TextContent& t, const Subpath& path, double start);
bool putTextInArea(TextContent& t, const Path& path);
// Libère le texte : de point, au départ du tracé ; de paragraphe, dans le cadre de la forme
void releaseText(TextContent& t);

// Repères du texte sur un tracé (outils Sélection de tracé et Sélection directe) : la place du texte, en longueurs dans
// son sens (flip : à rebours du tracé, de l'autre côté)
struct TextPathRange {
    double start = 0, end = 0;
    bool flip = false;
    bool operator==(const TextPathRange&) const = default;
};
// D'après la fin choisie, sinon d'après l'alignement ; rien si les paragraphes n'ont pas tous le même
std::optional<TextPathRange> textPathRange(const TextContent& t);
void setTextPathRange(TextContent& t, const TextPathRange& range);
// Un repère, ou le texte entier, avancé de by sur un tracé de cette longueur ; anchor : 0 à gauche, ½ centré, 1 à droite
enum class TextPathGrab : uint8_t { Start, End, Body };
double textPathAnchor(const TextContent& t);
TextPathRange movedTextPathRange(TextPathRange r, TextPathGrab grab, double by, double anchor, double length, bool closed);
TextPathRange mirroredTextPathRange(const TextPathRange& r, double length, bool closed); // la même place, de l'autre côté

} // namespace img

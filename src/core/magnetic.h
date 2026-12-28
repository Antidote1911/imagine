// Lasso magnétique : un contour de sélection qui se colle aux bords les plus nets près du pointeur (règles de
// PhotoCraft, crates/algo/src/magnetic.rs).
//
// Entre deux points d'ancrage, le contour est le chemin de pixels 8-connexe le moins coûteux, où les pixels sur un
// bord net et bien placé coûtent peu : le « fil vivant » de Mortensen et Barrett (Intelligent Scissors, 1995).
// Le coût d'un lien mêle la force du bord, son centre (suppression des non-maxima) et la direction du gradient ;
// la recherche reste dans un couloir de la largeur de détection autour du trajet du pointeur, qui tire un peu le
// contour vers lui là où il n'y a pas de bord. Les points sur un bord sont placés à son centre sous-pixel.
#pragma once

#include "types.h"

#include <functional>
#include <map>
#include <utility>
#include <vector>

namespace img {

struct MagneticSettings {
    double width = 10;    // largeur de détection (1 à 256 px)
    // Contraste (0,01 à 1) : une marche nette est un bord à partir de cette part de la plus forte dans la largeur de détection,
    // si bien qu'un bord pâle et seul compte (PhotoCraft #33367) ; il lui faut aussi 14 % de cette part de l'échelle entière,
    // contre le bruit. Une marche douce doit atteindre cette part de l'échelle entière.
    float contrast = 0.1f;
    MagneticSettings clamped() const;
    MagneticSettings withPressure(double pressure) const;
};

using Point2 = std::pair<double, double>;

class EdgeTracer {
public:
    // Lit les pixels RGBA prémultipliés d'un rectangle (dans l'image), ligne par ligne
    using Fetch = std::function<void(Rect, std::vector<Rgba8>&)>;
    EdgeTracer(Rect bounds, Fetch fetch) : bounds_(bounds), fetch_(std::move(fetch)) {}

    // Où va un point d'ancrage posé près de p : le centre du bord le plus marqué dans la largeur de détection,
    // ou p lui-même (gardé dans l'image) si aucun bord n'atteint le contraste
    Point2 snap(Point2 p, MagneticSettings s);
    // Le contour de from à to le long des bords proches de guide (trajet du pointeur entre les deux)
    std::vector<Point2> trace(Point2 from, Point2 to, const std::vector<Point2>& guide, MagneticSettings s);

    size_t cachedPixels() const;

private:
    struct Field;
    Field field(Rect area, const MagneticSettings& s);
    std::vector<Rgba8> pixels(Rect r);
    std::vector<Point2> tracePiece(Point2 a, Point2 b, const std::vector<Point2>& guide, MagneticSettings s);
    Point2 clampPoint(Point2 p) const;
    std::pair<int, int> pixel(Point2 p) const;

    Rect bounds_;
    Fetch fetch_;
    std::map<std::pair<int, int>, std::vector<Rgba8>> blocks_;
};

// Le contour en cours du Lasso magnétique. Les segments fixés vont d'une ancre à la suivante.
// Le dernier segment reste mobile tant qu'il n'a pas atteint l'espacement demandé.
class MagneticOutline {
public:
    MagneticOutline(EdgeTracer tracer, Point2 start, MagneticSettings search);
    // Écart des points d'ancrage, en pixels du document. Bouton enfoncé : 40 à 5 pixels selon la fréquence, à tout zoom.
    // Relâché : 164 à 24 pixels de l'écran, la moitié sous 100 % (mesuré sur Photoshop, PhotoCraft #11687)
    static double spacing(int frequency, double zoom, bool held = false);
    void press(Point2 p, bool alt, MagneticSettings search);
    void move(Point2 p, MagneticSettings search, double interval);
    void altChanged(bool alt);
    void release(bool alt, Point2 p);
    bool retract(MagneticSettings search);
    std::vector<Point2> close(bool straight, MagneticSettings search);
    const std::vector<Point2>& fixed() const { return fixed_; }
    const std::vector<Point2>& live() const { return live_; }
    const std::vector<size_t>& anchors() const { return anchors_; }
    Point2 start() const { return start_; }
    bool freehand() const { return freehand_; }
    bool straight() const { return straight_; }
    bool down() const { return down_; }

private:
    void follow(Point2 p, MagneticSettings search, double interval);
    void fasten();
    void endFreehand();
    void addPoint(Point2 p);
    EdgeTracer tracer_;
    Point2 start_, pointer_;
    std::vector<Point2> fixed_, live_, trail_;
    std::vector<size_t> anchors_{0};
    bool down_ = true, altPress_ = false, freehand_ = false, straight_ = false;
};

// Ramer–Douglas–Peucker : retire les points à moins de tol de la droite de leurs voisins gardés
std::vector<Point2> simplifyPolyline(const std::vector<Point2>& p, double tol);
double polylineLength(const std::vector<Point2>& p);

} // namespace img

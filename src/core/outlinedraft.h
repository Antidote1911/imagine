#pragma once
#include "magnetic.h"

#include <optional>
#include <vector>

namespace img {

// Touches tenues pendant un tracé
struct DraftKeys {
    bool shift = false, alt = false;
    bool operator==(const DraftKeys&) const = default;
};

// Sommet posé avec Maj (PhotoCraft #18114) : sur l'axe qui passe par `from` tant que le petit écart vaut au plus la moitié
// du grand, en gardant la coordonnée le long de l'axe ; au-delà, sur la diagonale, au petit écart
Point2 polygonStep(Point2 from, Point2 p);

// Contour en cours de tracé, commun au Lasso, au Lasso polygonal et au Remplissage de contour (PhotoCraft, OutlineDraft).
// - Lasso : glisser trace, relâcher ferme ; Alt pressé pendant le tracé passe en segments droits, un clic par sommet, et
//   relâcher Alt ferme. Alt tenu dès l'appui ne fait que soustraire, sauf sans sélection, où il commence en segments droits.
// - Polygonal : le sommet se pose au relâchement ; Alt + glisser trace à main levée. Maj ou Alt tenus depuis le premier appui
//   ne règlent que l'opération, jusqu'à ce qu'on les relâche.
class OutlineDraft {
public:
    enum class Kind { Lasso, Polygonal };
    enum class Step { None, Started, Changed, Closed, Line, Cancelled }; // Line : deux sommets, sans surface

    explicit OutlineDraft(Kind kind = Kind::Lasso) : kind_(kind) {}

    // zoom : pixels de la vue par pixel du document
    Step press(Point2 at, DraftKeys keys, double zoom, bool hasSelection);
    Step drag(Point2 at, DraftKeys keys);
    Step hover(Point2 at, DraftKeys keys);
    Step release(Point2 at, DraftKeys keys);
    Step keysChanged(DraftKeys keys);
    Step moveTo(Point2 at);     // barre d'espace : tout le contour suit le pointeur
    Step close();               // Entrée, double-clic
    Step closeAt(Point2 at, DraftKeys keys, double zoom); // Ctrl-clic : son point, puis la fermeture
    Step retract();             // le dernier sommet ; le seul abandonne le contour
    Step retractClicked();      // Lasso : les sommets cliqués seulement, le trait à main levée reste
    void cancel();

    Kind kind() const { return kind_; }
    bool isOpen() const { return !points_.empty(); }
    bool isDown() const { return down_ && isOpen(); }
    bool betweenClicks() const { return isOpen() && !down_; }
    bool altStarted() const { return altStarted_; } // Alt tenu au premier appui
    DraftKeys intent() const { return intent_; }    // touches qui règlent l'opération
    const std::vector<Point2>& points() const { return points_; }
    const std::vector<Point2>& closed() const { return closed_; } // points du contour qu'on vient de finir
    std::optional<Point2> band() const;                           // bout libre du segment élastique
    bool nearStart(Point2 at, double zoom) const;                 // un appui y fermerait le contour

private:
    DraftKeys held(DraftKeys keys);
    Point2 step(Point2 at, DraftKeys keys) const;
    Point2 follow(Point2 at, DraftKeys keys);
    bool append(Point2 p);
    bool appendClicked(Point2 p);
    bool hitsStart(Point2 at, double zoom) const;
    void reset();

    Kind kind_;
    std::vector<Point2> points_, closed_;
    std::vector<size_t> clicked_;       // sommets posés par un clic, ou là où Alt a été pressé
    std::optional<Point2> cursor_, lastRelease_;
    std::optional<size_t> following_;   // Polygonal : sommet qui suit le pointeur jusqu'au relâchement
    DraftKeys intent_;
    bool down_ = false, straight_ = false, retracted_ = false;
    bool altHeld_ = false, shiftHeld_ = false; // tenus depuis le premier appui
    bool altStarted_ = false;
};

} // namespace img

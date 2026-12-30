// Lissage du trait (barre d'options des outils de peinture : Lissage et ses options), comme Photoshop : le pinceau
// suit le pointeur avec du retard (mode exponentiel, avec rattrapage dans le temps), ou au bout d'une corde tendue ;
// les angles d'un trait rapide sont arrondis. Règles et constantes de PhotoCraft (crates/paint/src/dynamics.rs,
// Smoother et CornerCurve), mesurées sur Photoshop.
#pragma once

#include <cmath>
#include <optional>
#include <utility>
#include <vector>

namespace img {

struct SmoothingSettings {
    bool enabled = true;         // case Lissage du panneau Paramètres de forme : coupe le lissage sans perdre son taux
    float amount = 0.1f;         // 0..1 ; 10 % par défaut, comme Photoshop
    bool pulledString = false;   // Mode Corde tendue
    bool catchUp = true;         // Rattrapage du trait
    bool catchUpOnEnd = false;   // Rattrapage à la fin du trait
    bool adjustForZoom = true;   // Ajuster pour le zoom
    bool operator==(const SmoothingSettings&) const = default;
};

// Ce que mesure un stylet, outre sa pression : inclinaison (degrés, -90 à 90, X vers la droite, Y vers le bas), rotation
// du corps (degrés) et molette
struct PenPose {
    float tiltX = 0, tiltY = 0, rotation = 0, wheel = 1;
    bool pen = false; // faux : souris, sans aucune mesure
    bool rotates = false; // le stylet mesure sa rotation : 0 est alors une mesure
    double ms = 0; // temps du trait à ce point, pour la case Pas décochée (0 : trait sans horodatage)
    // La rotation va au plus court : de 350° à 10°, elle passe par 0, pas par 180
    PenPose toward(const PenPose& to, float t) const
    {
        const auto mix = [t](float a, float b) { return a + (b - a) * t; };
        const float turn = std::remainder(to.rotation - rotation, 360.0f);
        return {mix(tiltX, to.tiltX), mix(tiltY, to.tiltY), t >= 1 ? to.rotation : rotation + turn * t, mix(wheel, to.wheel), pen || to.pen, t <= 0 ? rotates : to.rotates};
    }
    // Écart avec une autre pose, au-delà de eps
    bool differs(const PenPose& o, float eps) const
    {
        return std::abs(tiltX - o.tiltX) > eps || std::abs(tiltY - o.tiltY) > eps || std::abs(std::remainder(rotation - o.rotation, 360.0f)) > eps ||
               std::abs(wheel - o.wheel) > eps;
    }
};

struct SmoothPoint {
    double x = 0, y = 0;
    float pressure = 1;
    double time = 0; // millisecondes (0 partout : trait sans horodatage)
    bool pen = false; // point d'un stylet : chaque point compte, même deux points du même instant
    PenPose pose{};   // ses mesures, lissées avec sa position
};

class Smoother {
public:
    // zoom : celui de la vue (longueur de la corde avec « Ajuster pour le zoom »)
    Smoother(const SmoothingSettings& settings, double zoom);
    // Un point du pointeur ; ajoute à out les positions du pinceau à parcourir
    void push(const SmoothPoint& p, std::vector<SmoothPoint>& out);
    // Fin du trait : avec « Rattrapage à la fin du trait », le pinceau rejoint le pointeur (pas en Corde tendue)
    void finish(std::vector<SmoothPoint>& out);
    // Le pinceau est-il encore en retard sur un pointeur arrêté (le rattrapage continue avec le temps) ?
    bool lagging() const;
    // Position du pinceau et longueur de la corde, en Corde tendue (la vue dessine le cercle)
    std::optional<std::pair<SmoothPoint, double>> pulledString() const;
    // La corde entre le pinceau et le pointeur, s'ils sont séparés
    std::optional<std::pair<SmoothPoint, SmoothPoint>> string() const;
    std::optional<SmoothPoint> last() const { return last_; }

    static double stringLength(const SmoothingSettings& s, double zoom); // en pixels du document
    static double pullFor(double amount);                                // fraction parcourue à chaque point du pointeur

private:
    bool active() const { return s_.enabled && s_.amount > 0; }

    SmoothingSettings s_;
    double zoom_;
    std::optional<SmoothPoint> pos_, last_;
    bool timed_ = false;
    // Trait horodaté : le pinceau avance vers le point d'avant le dernier ; dernier déplacement du pointeur, pas de
    // rattrapage faits depuis, et dernier pas
    std::optional<SmoothPoint> target_;
    double movedAt_ = 0, catchUpSteps_ = 0, steppedAt_ = 0;
};

// Arrondit les angles du chemin du pointeur : une courbe de Catmull-Rom centripète passe par tous les points. L'arc
// qui mène au dernier point attend le suivant, qui décide de sa direction. straightAtFlips (lissage au-dessus de
// 0 %) : une portion dont les virages s'opposent aux deux bouts (un zigzag) reste droite.
class CornerCurve {
public:
    explicit CornerCurve(bool straightAtFlips = false) : flips_(straightAtFlips) {}
    void push(const SmoothPoint& p, std::vector<SmoothPoint>& out);
    void finish(std::vector<SmoothPoint>& out); // trace l'arc en attente
    bool pending() const { return pending_; }

private:
    using Vec = std::pair<double, double>;
    Vec arc(const SmoothPoint& a, const SmoothPoint& b, const std::optional<std::pair<Vec, double>>& end, std::vector<SmoothPoint>& out) const;

    bool flips_;
    std::optional<SmoothPoint> prev_, last_;
    std::optional<Vec> startVelocity_;
    std::optional<double> startChord_;
    bool pending_ = false;
    std::optional<int> turnBefore_, turnPrev_;
};

// Le chemin du pinceau : le lissage, puis l'arrondi des angles (sauf en Corde tendue, ou case Lissage décochée)
class StrokeSmoother {
public:
    StrokeSmoother(const SmoothingSettings& settings, double zoom);
    void push(const SmoothPoint& p, std::vector<SmoothPoint>& out);
    void finish(std::vector<SmoothPoint>& out);
    // Pointeur arrêté, trait sans horodatage : trace l'arc en attente, sans rattraper le pointeur
    void settle(std::vector<SmoothPoint>& out)
    {
        if (curve_) curve_->finish(out);
    }
    // Un pointeur arrêté a-t-il encore quelque chose à tracer (retard, ou arc en attente) ?
    bool waiting() const { return smoother_.lagging() || (curve_ && curve_->pending()); }
    const Smoother& smoother() const { return smoother_; }

private:
    Smoother smoother_;
    std::optional<CornerCurve> curve_;
    std::optional<std::pair<double, double>> lastInput_;
};

} // namespace img

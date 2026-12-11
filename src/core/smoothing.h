// Lissage du trait (barre d'options des outils de peinture : Lissage et ses options), comme Photoshop : le pinceau
// suit le pointeur avec du retard (mode exponentiel, avec rattrapage dans le temps), ou au bout d'une corde tendue.
// Règles et constantes de PhotoCraft (crates/paint/src/dynamics.rs, Smoother), mesurées sur Photoshop.
#pragma once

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

struct SmoothPoint {
    double x = 0, y = 0;
    float pressure = 1;
    double time = 0; // millisecondes (0 partout : trait sans horodatage)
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
    static double pullFor(double amount);                                // fraction parcourue en 16 ms

private:
    bool active() const { return s_.enabled && s_.amount > 0; }
    double timedPull(double amount, const SmoothPoint& p, const std::optional<SmoothPoint>& previous, double dt);

    SmoothingSettings s_;
    double zoom_;
    std::optional<SmoothPoint> pos_, last_;
    bool timed_ = false;
    double straightRun_ = 0;
    std::optional<std::pair<double, double>> runDirection_;
};

} // namespace img

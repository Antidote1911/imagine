// Edition › Remplissage d'après le contenu… : les calculs de l'espace de travail, portés de PhotoCraft
// (crates/algo/src/content_aware.rs, mesures de Photoshop 25.4 faites par PhotoCraft) :
//
// - Zone d'échantillonnage Automatique (autoSampling) : dans la fenêtre d'échantillonnage, ce qui ressemble à l'entourage
//   de la sélection (moyenne et contraste locaux, regroupés en quelques familles autour du trou), arrêté par une coupe
//   minimale qui suit les contours.
// - Adaptation des couleurs (Aucune, Par défaut, Elevée, Très élevée) et adaptation par rotation, échelle et miroir : la
//   fenêtre est complétée de copies tournées, mises à l'échelle et retournées d'elle-même, posées à côté (séparées par des
//   pixels qui ne sont pas de l'image) pour que la recherche des pièces puisse les prendre (PatchMatch généralisé,
//   Barnes et al. 2010, sur un petit ensemble de transformations).
// - Brosse d'échantillonnage (paintStrokes), Lasso de la zone de remplissage (polygonMask), Dilater et Contracter
//   (growMask).
//
// Tampons entrelacés w × h × ch de flottants (couches du document, alpha droit en dernier).
#pragma once

#include "geometry.h"
#include "inpaint.h"

#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace img {

enum class ColorAdaptation : uint8_t { None, Default, High, VeryHigh };
enum class RotationAdaptation : uint8_t { None, Low, Medium, High, Full };

ColorFit colorLevel(ColorAdaptation level);
std::vector<float> rotationLevel(RotationAdaptation level); // angles ajoutés, en degrés

struct ContentFillOptions {
    ColorFit fit = ColorFit::standard();
    std::vector<float> rotations;
    bool scale = false, mirror = false;
    int alphaChannel = -1; // canal de couverture : recopié sans adaptation, ses pixels transparents écartés du repli
    uint64_t seed = 1;
};

// Les cases de Remplir, Contenu pris en compte : les pièces tournées par quarts de tour, mises à l'échelle et retournées
// (« contentAwareRotateFill », « contentAwareScaleFill » et « contentAwareMirrorFill » d'une action de Photoshop)
struct TurnedSources {
    bool rotation = false, scale = false, mirror = false;
    bool any() const { return rotation || scale || mirror; }
    bool operator==(const TurnedSources&) const = default;
};

// Remplit hole en recopiant seulement des pixels de source (hors du trou) ; rend tout le tampon, inchangé hors du trou.
// Sans rien à recopier : la moyenne des échantillons permis s'il y a de la transparence autour, sinon une membrane.
// Annulé : vide.
std::vector<float> contentFill(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole, const std::vector<uint8_t>& source,
                               const ContentFillOptions& options, const std::atomic<bool>* cancel = nullptr, const FillProgress& progress = {});

// La zone Automatique dans une fenêtre (tout le tampon) : les pixels qu'on peut recopier (jamais le trou). Tout ce qui
// n'est pas le trou quand elle serait trop petite. Annulé : vide.
std::vector<uint8_t> autoSampling(int w, int h, int ch, const std::vector<float>& img, const std::vector<uint8_t>& hole,
                                  const std::atomic<bool>* cancel = nullptr);

// Un trait de la Brosse d'échantillonnage : brosse ronde dure de diamètre size le long de points (pixels du document)
struct SamplingStroke {
    bool add = true;
    double size = 20;
    std::vector<std::array<double, 2>> points;
    Rect bounds() const;
    bool operator==(const SamplingStroke&) const = default;
};
// Peint les traits dans l'ordre sur mask (lignes de area) : un pixel dont le centre est à moins de la moitié de la taille
// du chemin d'un trait est mis (ajout) ou ôté (soustraction)
void paintStrokes(std::vector<uint8_t>& mask, Rect area, const std::vector<SamplingStroke>& strokes);
// Les pixels de area dont le centre est dans le polygone (règle pair-impair)
std::vector<uint8_t> polygonMask(Rect area, const std::vector<std::array<double, 2>>& points);
// Dilate (by > 0) ou contracte (by < 0) un masque de |by| pixels (distance euclidienne)
std::vector<uint8_t> growMask(const std::vector<uint8_t>& mask, int w, int h, int by);
// La taille de départ de la Brosse d'échantillonnage : le dixième du côté de la fenêtre d'échantillonnage
double defaultSamplingBrush(Rect hole);

} // namespace img

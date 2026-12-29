// Outil Sélection d'objet, porté de PhotoCraft (crates/algo/src/segment/grabcut.rs) : GrabCut (Rother,
// Kolmogorov et Blake, SIGGRAPH 2004), deux mélanges de cinq gaussiennes (objet et fond) et des coupes
// minimales répétées, sur une copie réduite ; le bord est ensuite recoupé à pleine résolution.
//  - rectangle (ou lasso) : l'extérieur est le fond, l'intérieur l'objet probable ;
//  - clic (outil de recherche d'objets) : la zone de couleur semblable autour du point, affinée de même.
#pragma once

#include "quickselect.h"

#include <array>
#include <functional>
#include <optional>
#include <vector>

namespace img {

struct DocumentColor;
struct Plane;

// Mélange de gaussiennes sur la couleur RVB (0 à 1)
struct Gmm {
    struct Component {
        float weight = 0;
        std::array<float, 3> mean{};
        std::array<std::array<double, 3>, 3> inv{};
        double logNorm = 0; // ln(poids) − ½ ln det Σ − 3/2 ln 2π
        double logWeighted(const std::array<float, 3>& z) const;
    };
    std::vector<Component> comps;
    static std::optional<Gmm> fit(const std::vector<std::array<float, 3>>& samples, int k);
    std::optional<Gmm> refit(const std::vector<std::array<float, 3>>& samples) const;
    int componentOf(const std::array<float, 3>& z) const;
    float negLog(const std::array<float, 3>& z) const; // −ln p(z), borné
};

// Sélection d'objet dans rect (pixels du document) ; inside, s'il est donné (lasso), dit quels pixels de rect sont
// dans la forme tracée (rect.w × rect.h)
std::optional<QuickRegion> objectSelect(const QuickSampler& sampler, int width, int height, Rect rect, const std::vector<bool>* inside = nullptr);
// Sélection › Sujet (crates/algo/src/segment/subject.rs de PhotoCraft) : l'objet le plus saillant de l'image.
// Photoshop emploie un modèle appris ; PhotoCraft s'en approche par la saillance (superpixels SLIC, connexité au
// bord de Zhu et al. 2014, contraste pondéré, saillance « frequency-tuned » d'Achanta et al. 2009), un seuil
// d'Otsu, puis deux passes de GrabCut, la seconde avec un modèle du seul fond
std::optional<QuickRegion> selectSubject(const QuickSampler& sampler, int width, int height);
// Sélection › Zone de mise au point… (crates/algo/src/segment/focus.rs de PhotoCraft) : les parties nettes de l'image.
// Netteté = énergie locale du laplacien (Nayar et Nakagawa 1994) sur une copie réduite, rapportée à son 99e centile ;
// noise (0 à 1, Bruit d'image) retire un plancher, range (0 à 1, Plage de mise au point) abaisse le seuil. Le masque
// est lissé par un filtre guidé sur l'image (He, Sun et Tang 2010) pour suivre les bords, nettoyé, puis agrandi avec
// un bord doux
std::optional<QuickRegion> focusArea(const QuickSampler& sampler, int width, int height, float range, float noise);
// Une seule analyse de l'image fusionnée, réutilisée par les deux réglages de la boîte.
// La couverture est aux dimensions du document, ou vide si aucune zone n'est nette.
class FocusAnalysis {
public:
    FocusAnalysis(const QuickSampler& sampler, int width, int height);
    float suggestedNoise() const { return noise_; }
    float suggestedRange(float noise) const;
    std::vector<uint8_t> coverage(float range, float noise) const;

private:
    int width_, height_, w_ = 0, h_ = 0, step_ = 1;
    std::vector<std::array<float, 3>> pixels_;
    std::vector<float> energy_;
    float noise_ = 0;
};
// Netteté normalisée (0 à 1) de chaque pixel d'une image RVB (0 à 1), pour les tests
std::vector<float> focusSharpness(const std::vector<std::array<float, 3>>& px, int w, int h, float noise);
// Sélection › Ciel (crates/algo/src/segment/sky.rs de PhotoCraft, sans modèle appris) : vraisemblance de ciel par
// pixel (couleur bleue, blanche ou chaude, peu de texture) sur une copie réduite, croissance depuis le haut de
// l'image, ciel vu entre les branches par un mélange de gaussiennes, puis bord affiné à pleine résolution par un
// filtre guidé. threshold et softness de 0 à 100 (50 par défaut) ; rien si aucun ciel plausible
std::optional<QuickRegion> selectSky(const QuickSampler& sampler, int width, int height, float threshold = 50, float softness = 50);
// Vraisemblance de ciel d'une couleur seule (0 à 1), pour les tests
float skyColourPrior(const std::array<float, 3>& p);
// Partage d'une carte de netteté en une partie nette et une partie floue (0 : aucun, 1 : franc) ; Sujet y mêle alors
// la netteté à la saillance
float focusSplit(const std::vector<float>& sharp);
// Saillance de chaque pixel d'une image RVB (0 à 1), pour les tests
std::vector<float> subjectSaliency(const std::vector<std::array<float, 3>>& px, int w, int h);
// L'objet sous le point (x, y) ; rien sur un fond qui touche presque tout le bord de l'image
std::optional<QuickRegion> objectAt(const QuickSampler& sampler, int width, int height, float x, float y);
// Un clic qui ne trouve pas d'objet dans le calque de pixels layer (PhotoCraft #12863) : tout le document si le calque y est uni,
// ou le document sans l'unique objet du calque quand le clic tombe à côté ; rien sinon. Jamais plein : 254 sur 255
std::optional<QuickRegion> objectAreaAt(const Plane& layer, const DocumentColor& color, int width, int height, int x, int y);
QuickRegion wholeObjectArea(int width, int height); // tout le document, à 254 : un clic avec un groupe actif
// L'outil de recherche considère un point couvert dès la moitié de la couverture.
bool objectCovers(const QuickRegion& region, int x, int y);
// « Afficher tous les objets » : les objets distincts rencontrés sur la grille de PhotoCraft.
// Une annulation abandonne le parcours entre deux points et ne rend aucun résultat partiel.
std::vector<QuickRegion> findAllObjects(const QuickSampler& sampler, int width, int height, const std::function<bool()>& cancelled = {});
// « Choisir un objet » du Pinceau de réglage : comme objectAt, mais un objet posé dans un autre en fait partie, une
// zone texturée est un objet, une image unie aussi (tout le document), et un objet uni à peine contrasté se trouve
std::optional<QuickRegion> chooseObjectAt(const QuickSampler& sampler, int width, int height, float x, float y);

} // namespace img

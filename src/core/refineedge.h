// Sélection › Sélectionner et masquer… : amélioration du contour d'une sélection (ou d'un masque de fusion), portée de
// PhotoCraft (crates/algo/src/matting.rs, matting/brush.rs, matting/morphology.rs, engine-core/src/select_mask_edits.rs).
//
// - Le bord suit l'image par le filtre guidé (He, Sun et Tang 2010) : filtrée avec l'image pour guide, la sélection
//   prend les transitions douces de l'image (cheveux, flou) dans une bande de « Rayon » pixels autour de son bord.
//   « Rayon dynamique » adapte la bande, pixel par pixel, à la largeur de transition observée dans l'image.
// - Puis, dans l'ordre de Photoshop : Lisser, Contour progressif (gaussienne, σ mesuré), Contraste et Décaler le contour
//   (les chances a / (1 − a) de chaque pixel multipliées par 49^(décalage / 100)).
// - Pinceau d'amélioration du contour : là où il ajoute, la couverture est estimée d'après l'image (couleurs moyennes
//   proches de l'objet et du fond) ; là où il retire (Alt), le bord d'origine reste.
// - Décontaminer les couleurs : la couleur des pixels de la frange va vers la moyenne des pixels voisins entièrement
//   sélectionnés, dosée par la Quantité et la transparence de la frange.
// - Les outils de l'espace de travail (Sélection rapide, Pinceau, Lasso, Sélection d'objet, Sélectionner le sujet,
//   Effacer la sélection, Inverser) modifient la sélection, dans l'ordre, avant l'amélioration.
//
// Le travail se fait par tuiles de 256 pixels, et seulement près du bord de la sélection.
#pragma once

#include "layer.h"
#include "mask.h"
#include "quickselect.h"

#include <functional>
#include <optional>
#include <vector>

namespace img {

// Réglages de Sélectionner et masquer (unités de Photoshop)
struct RefineParams {
    float radius = 0;       // Détection des contours › Rayon, en pixels (0 : pas de détection)
    bool smartRadius = false; // Rayon dynamique
    float smooth = 0;       // Lisser, 0 à 100
    float feather = 0;      // Contour progressif, en pixels
    float contrast = 0;     // Contraste, 0 à 100
    float shiftEdge = 0;    // Décaler le contour, −100 à 100

    int gfRadius() const;
    float smoothSigma() const;
    float featherSigma() const;
    float shiftOdds() const;
    bool usesImage() const { return radius > 0; }
    int halo() const;   // pixels lus autour d'un pixel calculé
    int spread() const; // jusqu'où le masque amélioré peut dépasser l'original
};

// Moyenne sur une boîte de rayon r (fenêtre coupée au bord, divisée par le nombre de pixels)
std::vector<float> boxMean(const std::vector<float>& src, int w, int h, int r);
// Filtre guidé avec un guide en couleur (He et al., éq. 19 à 21)
std::vector<float> guidedFilterColor(const std::vector<std::array<float, 3>>& guide, const std::vector<float>& p, int w, int h, int r, float eps);
// Flou gaussien séparable (bords prolongés)
std::vector<float> gaussianBlur(const std::vector<float>& src, int w, int h, float sigma);
// Dilatation (grow) ou érosion en niveaux de gris par l'élément octogonal de rayon r (carrés et croix 3 × 3 alternés)
std::vector<float> morph(const std::vector<float>& src, int w, int h, int r, bool grow);
// Largeur de transition (pixels) de la luminance du guide : étendue locale / plus forte pente locale, fenêtre de rayon r
std::vector<float> edgeWidth(const std::vector<std::array<float, 3>>& img, int w, int h, int r);

// Trait du Pinceau d'amélioration du contour
struct EdgeStroke {
    std::vector<PointF> points;
    float size = 30; // diamètre, 1 à 5000 pixels
    bool add = true; // faux : le trait rend le bord d'origine (Alt)
    bool operator==(const EdgeStroke&) const = default;
};

// Les traits du Pinceau d'amélioration du contour peints sur le document : par pixel, une couverture signée
// (−1 : bord d'origine gardé, +1 : couverture estimée d'après l'image), les traits successifs se mêlant.
class EdgeBrush {
public:
    static std::optional<EdgeBrush> make(const std::vector<EdgeStroke>& strokes, Rect canvas);
    float at(int x, int y) const;
    std::vector<float> read(Rect r) const; // r.w × r.h
    Rect bounds() const { return bounds_; }
    Rect addedBounds() const { return added_; } // là où un trait ajoute
    int window() const { return window_; }      // rayon de la boîte des couleurs estimées
    bool touches(Rect r) const;

private:
    Rect bounds_, added_;
    int window_ = 4;
    std::vector<std::pair<std::pair<int, int>, std::vector<int8_t>>> tiles_; // (tx, ty) triés → valeurs × 127
    const std::vector<int8_t>* tileAt(int tx, int ty) const;
};

// Améliore la couverture m (w × h) ; img est le guide (couleur sur gris moyen, 0 à 1), nécessaire avec un rayon ou
// un pinceau qui ajoute. brush : valeurs du pinceau sur la même zone (ou vide), window son rayon. Pour les tests.
std::vector<float> refineBuffer(const std::vector<std::array<float, 3>>* img, const std::vector<float>& m, int w, int h, const RefineParams& p,
                                const std::vector<float>* brush = nullptr, int window = 4);

// Guide du filtre : couleur droite composée sur un gris moyen, comme PhotoCraft (c·a + 0,5·(1 − a))
std::vector<std::array<float, 3>> guideImage(const QuickSampler& sampler, Rect r);

// Sélection améliorée (vide : plus rien de sélectionné). sel a la taille du document.
Mask refineMask(const QuickSampler& sampler, const Mask& sel, const RefineParams& p, const EdgeBrush* brush = nullptr);
// Sélection rapide › Améliorer le contour. Recoupe guidée par l'image et léger adoucissement côté intérieur.
Mask enhanceQuickSelection(const QuickSampler& sampler, const Mask& sel);

// Afficher le contour : la bande de r pixels de part et d'autre du bord (dilatée − érodée), avec les traits du pinceau
// (ajout : au moins leur valeur ; retrait : diminuée d'autant)
Mask edgeBand(const Mask& sel, int r, const EdgeBrush* brush);

// Décontaminer les couleurs : pixels prémultipliés du calque (plane, en coordonnées du document par ses x et y) ;
// alpha est la sélection améliorée. radius : Rayon de la détection, amount : Quantité 0 à 100.
void decontaminate(Plane& plane, const Mask& alpha, float radius, float amount);

// Calque › Cache › Décontamination des couleurs… (PhotoCraft) : la même décontamination, l'alpha du calque servant de
// sélection, même hors du document. Rayon 1 à 100 px, Quantité 0 à 100. Rend la zone modifiée.
// mask : le masque du calque, s'il en a un ; quand tous les pixels du calque sont opaques, c'est lui qui le détoure, et les
// couleurs qu'il montre en entier s'étendent au reste de son cadre, chaque pixel prenant celle du plus proche (PhotoCraft
// #27187). Un masque à bord franc, ou réglé en densité ou en contour progressif, ne change rien.
Rect colorDecontaminate(Plane& layer, float radius, float amount, const LayerMask* mask = nullptr, Rect canvas = {});

// Pinceau de l'espace de travail : trait rond de dureté 0 à 100 (couverture adoucie au-delà du cœur)
Mask brushMask(const std::vector<PointF>& points, float size, float hardness, int width, int height);

// Une retouche de la sélection par un outil de l'espace de travail, dans l'ordre où l'utilisateur les a faites
struct SelectionEdit {
    enum class Tool { Quick, Brush, Lasso, Object, Subject, Clear, Invert };
    enum class SubjectMode { Replace, Add, Subtract };
    Tool tool = Tool::Clear;
    std::vector<PointF> points; // Sélection rapide, Pinceau, Lasso (au moins 3 points)
    float size = 30;            // Sélection rapide, Pinceau
    float hardness = 100;       // Pinceau
    bool add = true;            // faux : Soustraire (Alt)
    bool sampleAllLayers = false;
    bool objectRect = false;    // Sélection d'objet : rectangle tracé (rect) ou objet sous le point (points[0])
    Rect rect;
    SubjectMode subjectMode = SubjectMode::Replace;
    bool operator==(const SelectionEdit& o) const = default;
};

// Applique les retouches à la sélection de départ (vide : rien de sélectionné). samplerFor(sampleAllLayers) donne les
// pixels lus par la Sélection rapide, la Sélection d'objet et Sujet. Deux Inverser de suite s'annulent.
Mask applyEdits(const Mask& base, const std::vector<SelectionEdit>& edits, int width, int height,
                const std::function<QuickSampler(bool sampleAllLayers)>& samplerFor);

// La sélection réduite d'un facteur k (chaque pixel prend la plus forte couverture de son bloc), pour l'aperçu
Mask reduceMask(const Mask& m, int k);

} // namespace img

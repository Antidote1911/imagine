// Outils de retouche : Goutte d'eau, Netteté, Doigt, Densité −, Densité +, Eponge (règles de PhotoCraft,
// crates/algo/src/retouch.rs et crates/engine-paint/src/cmd/retouch_cmds/dab.rs).
//
// Le trait pose des tampons comme le pinceau ; chaque tampon change les pixels sous la forme :
// - Densité − et + : chaque pixel est modifié une seule fois, depuis sa couleur d'avant le trait, mélangé selon
//   la couverture accumulée par le trait (l'exposition plafonne le trait comme l'opacité plafonne la peinture) ;
// - Eponge : chaque tampon sature ou désature le résultat du précédent (réponse mesurée de Photoshop) ;
// - Goutte d'eau et Netteté : chaque tampon rapproche les pixels de leur flou 3 x 3 ou de leur renforcement ;
// - Doigt : une couleur portée de tampon en tampon est déposée puis reprise.
#pragma once

#include "blend.h"
#include "brush.h"
#include "layer.h"
#include "mask.h"
#include "nativepixels.h"
#include "paintnative.h"
#include "retouchkernels.h"

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace img {

enum class RetouchKind { Blur, Sharpen, Smudge, Dodge, Burn, Sponge, ColorReplace, BackgroundErase };
// Remplacement de couleur : échantillonnage et limites (comme dans Photoshop)
enum class ReplaceSampling { Continuous, Once, BackgroundSwatch };
enum class ReplaceLimits { Discontiguous, Contiguous, FindEdges };
// Poids d'un tampon de la Gomme d'arrière-plan pour un écart d de la couleur échantillonnée (pour les tests)
float gradedWeightForTest(float d, float tol);
enum class ToneRange { Shadows, Midtones, Highlights };
// Ce que Densité − ou + éclaircit, tant que les courbes mesurées en dépendent : les pixels du calque, son masque, une couche alpha
// ou le mode Masque, une seule couche d'un document RVB, et le reste (masque filtrant, encre), non mesuré
enum class ToneTarget { Pixels, LayerMask, Alpha, OneChannel, Other };

struct RetouchSettings {
    RetouchKind kind = RetouchKind::Blur;
    BlendMode mode = BlendMode::Normal; // Goutte d'eau, Netteté, Doigt
    float strength = 0.5f;              // « Intensité » : Goutte d'eau, Netteté et Doigt, chacun la sienne (PhotoCraft #33405)
    bool protectDetail = true;          // Netteté : « Protéger les détails »
    bool fingerPainting = false;        // Doigt : « Peinture au doigt » (part de la couleur de premier plan)
    ToolColor finger{0, 0, 0, 255};     // couleur de premier plan, alpha droit ; au-delà du blanc en 32 bits pour le Doigt
    ToneRange range = ToneRange::Midtones; // Densité : « Plage »
    float exposure = 0.5f;                 // Densité : « Exposition »
    bool protectTones = true;              // Densité : « Protéger les tons »
    bool saturate = false;                 // Eponge : « Saturer » (sinon « Désaturer »)
    bool vibrance = true;                  // Eponge : « Vibrance »
    // Cible à une seule couche (masque de fusion) : Densité aux tons moyens à 50 % et Eponge au flux de 50 % avec
    // Vibrance y ont la réponse mesurée de Photoshop sur un gris (PhotoCraft)
    bool altSwap = false; // Densité prise à l'autre outil par Alt : ses courbes sont plus fortes sans « Protéger les tons »
    bool singleChannel = false;
    ToneTarget toneTarget = ToneTarget::Pixels;
    bool someChannels = false; // une partie des couches de couleur seulement : Densité − y suit la luminance (PhotoCraft #12680), le Doigt y garde l'ancien étalement
    bool ink = false; // Densité − et + sur un ton direct ou une encre Multicouche, qui gardent l'encre : elles agissent sur son ton (PhotoCraft #33245)
    // Remplacement de couleur : mode (Teinte, Saturation, Couleur, Luminosité) dans mode, couleur de premier
    // plan dans finger ; les pixels proches de l'échantillon (d'avant le trait) prennent la couleur
    ReplaceSampling sampling = ReplaceSampling::Continuous;
    ReplaceLimits limits = ReplaceLimits::Contiguous;
    float tolerance = 0.3f; // écart maximal d'une composante RVB, 0 à 1
    bool antialias = true;
    Rgba8 swatch{255, 255, 255, 255}; // couleur d'arrière-plan (« Pastille d'arrière-plan »)
    // Gomme d'arrière-plan : finger est la couleur de premier plan protégée
    bool protectForeground = false;
    // Remplacement de couleur et Gomme d'arrière-plan : la tolérance suit la pression du stylet, tampon par tampon
    bool pressureTolerance = false;
    bool operator==(const RetouchSettings&) const = default;
};

// Fonctions par couleur (RVB droit, 0 à 1), exposées pour les tests
float toneCurve(float v, float e, ToneRange range, bool burn);
// Sans « Protéger les tons », Densité + suit ses propres courbes, couche par couche (PhotoCraft #12659)
// Avec, l'une et l'autre suivent les leurs en RVB 8 et 16 bits, et la teinte reste (PhotoCraft #12663, #12680) ; byLuma :
// ailleurs, où ce n'est pas mesuré, la luminance bouge
// Un tampon de Densité − sans « Protéger les tons », en RVB 8 bits seulement : les mesures à 50 et 100 % d'exposition, à deux
// niveaux près (PhotoCraft #12679)
float dodgeCurve(float v, float e, ToneRange range);
void dodgeBurn(float c[3], float e, ToneRange range, bool burn, bool protectTones, bool byLuma = false);
// Densité − ou + obtenue par Alt depuis l'autre outil, sans « Protéger les tons », en RVB 8 bits (PhotoCraft #12676, #12679) : rien pour
// une gamme non mesurée, qui garde la courbe de l'outil
std::optional<float> altSwapToneCurve(float v, float e, ToneRange range, bool burn);
void spongeRgb(float c[3], float coverage, float spacing, bool saturate, bool vibrance);
float singleChannelMidtones(float v, bool burn);
// La même à toute exposition : mesurée à 50 %, elle croît en proportion (PhotoCraft #33247, #33508). Densité − a aussi ses courbes
// des tons foncés, seules à éclaircir le noir, et des tons clairs (#33510)
float singleChannelTone(float v, float e, ToneRange range, bool burn);
// La réponse d'une seule couche s'applique-t-elle, avec Protéger les tons ? En gris 8 bits et sur un masque de fusion, Densité − à toute
// gamme et toute exposition, Densité + aux tons moyens à 50 % seulement ; sur les autres cibles à une couche, aux tons moyens
enum class GreyTone { None, Half, Any };
GreyTone greyTone(const RetouchSettings& s, bool grey, SampleType sample);
float spongeSingleChannel(float v, float coverage, bool saturate);

class RetouchStroke {
public:
    // brush : taille, dureté, espacement, pression ; son flux sert à l'Eponge. clip : zone du document (les
    // voisins hors d'elle répètent le bord). keepAlpha : pixels transparents verrouillés.
    RetouchStroke(Plane& layer, const BrushSettings& brush, const RetouchSettings& settings, Rect clip, Mask selection = {},
                  bool keepAlpha = false);
    Rect begin(float x, float y, float pressure, PenPose pen = {});
    Rect lineTo(float x, float y, float pressure, PenPose pen = {});
    // Densité à l'aérographe (forme à accumulation) : le temps passe, en ms depuis le début du trait
    Rect advanceTime(double ms);
    const BrushSettings& settings() const { return b_; }
    // « Échantillonner tous les calques » (Goutte d'eau, Netteté, Doigt) : les tampons travaillent sur une copie de
    // l'image visible (seen, en coordonnées du document) et déposent leur résultat sur le calque, même vide
    void setVisible(Plane seen)
    {
        own_ = base_;
        base_ = seen.pixels;
        seen_ = std::move(seen);
    }

private:
    Rect dab(float x, float y, float pressure, bool timed = false);
    Rect stamp(const BrushStroke::Dab& d, float pressure, bool timed);
    void prepareDetail(Rect box, float moved, float radius);
    // Document 16 ou 32 bits, CMJN, Lab ou gris : le même tampon sur ses valeurs exactes (retouchnative.cpp), dans une
    // copie de travail flottante gardée pendant tout le trait. cov : couverture de box
    struct DabAt {
        float x, y, pressure;
        bool first, timed, repeat; // repeat : même centre que le tampon d'avant
    };
    Rect dabExact(Rect box, const std::vector<float>& cov, const std::vector<float>& mods, const DabAt& at);
    // Goutte d'eau sur le calque même, tuile par tuile ; cover(zone) calcule la couverture d'une part du tampon, dans cov, et rend
    // vrai si elle n'est pas nulle
    Rect blurExact(Rect box, const std::vector<float>& cov, const std::function<bool(Rect)>& cover);
    void smudgeExact(Rect box, const std::vector<float>& cov, const DabAt& at, std::vector<float>& out);
    // Doigt sous 100 % d'intensité ; rien où ce n'est pas mesuré, et le tampon ordinaire le remplace
    std::optional<Rect> smudgeAlong(Rect box, const std::vector<float>& cov, float cx, float cy, float r, bool start);
    void readWork(Rect r, float* out); // coordonnées du document
    void writeWork(Rect r, const float* in);
    void readBase(Rect r, float* out) const;
    bool tooThin(float x, float y, float pressure, Rect& replayed);
    Rect eraserLine(float dx, float dy, float dist, float pressure);
    float radiusFor(float pressure) const;
    float stepFor(float pressure) const;

    Plane& layer_;
    TileBuffer base_; // le calque au début du trait
    std::optional<Plane> seen_;
    TileBuffer own_; // avec seen_ : le calque au début du trait (base_ est alors l'image visible)
    BrushSettings b_;
    RetouchSettings s_;
    Rect clip_;
    Mask selection_;
    bool keepAlpha_;
    retouch::StrokeCells::Map tones_; // Densité − et + : ce que le trait a fait de chaque pixel
    bool wetMeasured_ = false; // Remplacement de couleur aux Bords humides : measuredWetEdges
    std::vector<float> dabCoverage_, working_, result_; // couverture d'un tampon, zone qu'il lit et ce qu'il en fait
    std::vector<float> detailBlur_; // Protéger les détails : le flou des lignes, gardé d'un tampon au suivant
    std::vector<uint8_t> underTip_; // Remplacement de couleur aux limites reliées : les pixels sous la pointe, même hors de la sélection
    std::vector<float> carry_;                                             // Doigt : couleur portée (prémultipliée)
    int carryRadius_ = 0;
    Rect lastBox_; // Doigt : le tampon d'avant
    // Remplacement de couleur : un tampon que l'espacement met au bout du trait attend que le pointeur le dépasse
    // (PhotoCraft #12524), à sa place et dans la direction qu'il avait
    struct Held {
        float x, y, pressure, dx, dy;
        PenPose pen;
    };
    std::optional<Held> due_;
    Rect releaseHeld(float dx, float dy);
    bool outsideSelection(int x, int y) const; // Remplacement de couleur
    std::unique_ptr<BrushStroke> dynamics_; // génère les tampons, sans peindre sur le calque
    std::shared_ptr<const TextureImage> texture_; // « Appliquer la texture à chaque pointe » : la seule qui serve ici
    PenPose penFrom_{}, penTo_{};
    float detailShare_ = 1;
    Rect detailBox_;
    std::vector<float> detailCoverage_; // maximum déjà appliqué par les tampons de même centre
    bool first_ = true;
    float x_ = 0, y_ = 0, p_ = 1, next_ = 0;
    SpeedSpacing speed_; // Doigt, case Pas décochée
    float lastX_ = 0, lastY_ = 0, lastRadius_ = 0.5f;
    std::vector<std::array<float, 3>> thin_; // Gomme d'arrière-plan : points d'avant la première pointe d'un demi-pixel
    bool held_ = false;                      // ces points attendent encore
    double time_ = 0, timeAcc_ = 0;          // aérographe
    std::optional<std::array<float, 4>> once_; // échantillonnage « Une fois »
    std::optional<std::array<float, 5>> onceExact_; // la même, en couches du document
    bool onceTaken_ = false;
    std::shared_ptr<const DocumentColor> exact_;
    std::unordered_map<uint64_t, std::vector<float>> work_; // par tuile : les couches du document puis l'alpha
};

// Outil Yeux rouges (règle de PhotoCraft, algo/src/redeye.rs) : dans un carré autour du clic (un huitième du petit côté
// du document), la zone rouge reliée la plus proche, si elle a la forme d'une pupille, devient un gris neutre, plus
// sombre vers son centre ; pupilSize (1 à 100) élargit le cœur sombre, darken (0 à 100) le fonce. Un clic sur de la
// peau seule la désature un peu ; sur un pixel transparent, rien.
// selection dose l'effet ; keepClear laisse les pixels transparents. Rend la zone modifiée (vide : rien trouvé).
// box (non vide) : rectangle tracé autour de l'œil ; la recherche et la correction s'y limitent.
Rect redEye(Plane& layer, Rect clip, int cx, int cy, float pupilSize, float darken, const Mask& selection = {}, bool keepClear = false,
            Rect box = {});

} // namespace img

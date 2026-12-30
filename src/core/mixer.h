// Outil Pinceau mélangeur (règles de PhotoCraft, crates/paint/src/mixer.rs) : la forme porte un réservoir de
// peinture (la couleur de premier plan) qui s'épuise le long du trait selon la Charge, et ramasse la couleur du
// calque sous elle selon l'Humidité ; le Mélange dose la part de la couleur ramassée dans ce qui est déposé, et le
// Flux la quantité déposée à chaque touche.
#pragma once

#include "brush.h"
#include "layer.h"
#include "mask.h"
#include "nativepixels.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <unordered_map>
#include <vector>

namespace img {

// Poids d'un tampon de la couleur qu'il ramasse : le milieu de la forme (sa couverture à la puissance 6)
inline float mixerPickupWeight(float w) { return w * w * w * w * w * w; }
// Les trois parts qui suivent sont ajustées par PhotoCraft sur les traînées de Photoshop, dans ses neuf mélanges humides et son
// réglage de départ (#11942, #33481). Sous 10 % d'Humidité, elles rejoignent celles d'une forme sèche.
// Part du chemin vers la couleur du calque que la couleur ramassée fait à chaque tampon : le Mélange l'accélère, l'Humidité la
// ralentit, si bien qu'un trait humide traîne la peinture plus loin
inline float mixerPickupStep(float wet, float mix)
{
    return std::clamp(wet / 0.1f, 0.0f, 1.0f) * std::min(std::exp(-1.3f + 0.85f * mix - 1.26f * wet), 1.0f);
}
// Part de la charge entière dans la couleur d'un tampon posé sur de la peinture ; celle du calque a le reste. Elle ne dépend
// que du Mélange : 39 % à 0, 17 % à 50 %, rien à 100 %. Une forme sèche pose la charge seule
inline float mixerLoadShare(float wet, float mix)
{
    return 1 - std::clamp(wet / 0.1f, 0.0f, 1.0f) * (1 - 0.39f * std::pow(std::max(1 - mix, 0.0f), 1.17f));
}
// Dans la peinture du calque, part que la forme traîne ; le reste est celle qui se trouve déjà sous chaque pixel. À peine
// humide et tout mêlé, le trait laisse le calque presque intact ; à partir de 65 % d'Humidité, il traîne tout
inline float mixerDragShare(float wet, float mix) { return std::pow(std::clamp(wet / 0.65f, 0.0f, 1.0f), 1.6f * mix * mix); }

// Longueur de trait (px) que la charge fournit avant de sécher, puis ce qu'il reste au-delà
float mixerSupplyLength(float load);
float mixerSupplyLeft(float load, float travelled);

struct MixerSettings {
    float wet = 0.5f, load = 0.5f, mix = 0.5f, flow = 1.0f; // 0..1
    bool loadAfterStroke = true, cleanAfterStroke = true;
    bool operator==(const MixerSettings&) const = default;
};

// État de la forme entre les traits (couleurs en RVBA droit, 0..1)
struct MixerState {
    std::optional<std::array<float, 4>> reservoir; // peinture chargée
    float amount = 0;                              // part du réservoir qui reste
    std::optional<std::array<float, 4>> pickup;    // couleur ramassée sur le calque
    std::optional<std::array<float, 4>> color;     // couleur de premier plan du dernier chargement
    bool cleaned = false; // « Nettoyer la forme » l'a vidée : le chargement automatique la laisse vide
    std::optional<std::array<float, 4>> sampledOver; // couleur de premier plan quand la charge vient de l'image
    std::vector<std::array<float, 4>> tip; // Alt + clic : l'image sous la forme, 64 × 64 cases (vide : charge unie)
    void load(std::array<float, 4> c)
    {
        cleaned = false;
        tip.clear();
        sampledOver.reset();
        reservoir = c;
        amount = 1;
    }
    void clean()
    {
        reservoir.reset();
        amount = 0;
        pickup.reset();
        tip.clear();
        sampledOver.reset();
    }
    // « Nettoyer la forme » : elle reste vide jusqu'à « Charger la forme » ou une autre couleur (PhotoCraft)
    void cleanBrush()
    {
        clean();
        cleaned = true;
    }
    // Alt + clic : la couleur du point cliqué (« Charger uniquement les couleurs unies »), ou l'image sous la forme,
    // telle que le pinceau la pose (pointe, angle, dynamique) ; read rend un pixel en RVBA droit. Une forme entière vide vide la brosse. Rend faux si rien n'a été pris.
    bool sample(const std::function<std::array<float, 4>(int, int)>& read, float x, float y, const BrushSettings& brush, bool solid,
                std::array<float, 4> foreground, bool loadAfter, float pressure = 1, PenPose pen = {});
    // Début d'un trait : une autre couleur de premier plan recharge la forme
    void beginStroke(std::array<float, 4> c)
    {
        if (color != c) {
            load(c);
            color = c;
        }
    }
    // Fin d'un trait : « Nettoyer » puis « Charger » après chaque trait, comme les boutons de la barre d'options
    void endStroke(std::array<float, 4> c, bool cleanAfter, bool loadAfter)
    {
        // Une charge prise sur l'image se recharge à l'identique tant que la couleur de premier plan reste la même
        const bool reload = loadAfter && !cleaned, sampled = reservoir && sampledOver == c;
        std::vector<std::array<float, 4>> kept;
        if (reload) kept = std::move(tip);
        const std::array<float, 4> paint = reservoir && (sampled || !kept.empty()) ? *reservoir : c;
        if (cleanAfter) clean();
        if (reload) {
            load(paint);
            tip = std::move(kept);
            if (sampled) sampledOver = c;
        }
        color = c;
    }
    bool operator==(const MixerState&) const = default;
};

class MixerStroke {
public:
    // sample : où la forme ramasse la couleur (le calque cible, ou l'image fusionnée avec « Échantillonner tous les
    // calques ») ; nullptr : le calque cible. Le pinceau donne la pointe, la Dynamique de forme, la Diffusion, la Texture à
    // chaque pointe, la Pose, le Transfert et l'Aérographe ; ni l'opacité, ni la Forme double, ni la Dynamique de la couleur.
    MixerStroke(Plane& target, const Plane* sample, const BrushSettings& brush, MixerSettings m, MixerState& state, Rect bounds,
                const Mask& selection, bool lockTransparency);
    Rect begin(float x, float y, float pressure = 1, PenPose pen = {});
    Rect lineTo(float x, float y, float pressure = 1, PenPose pen = {});
    Rect finish(); // le premier tampon qui attendait la direction du trait, resté sans mouvement
    bool holdsFirst() const { return first_.has_value(); }
    Rect advanceTime(double ms); // Aérographe, le pointeur immobile ; ms depuis le début du trait
    const BrushSettings& settings() const { return brush_; }

private:
    using Dab = BrushStroke::Dab;
    Rect step(float x, float y, float pressure, float along); // les tampons d'un pas, along px après le dernier point
    Rect dab(const Dab& d, float path); // path : longueur du trait jusqu'à lui
    // Charge prise sur l'image : la case de la forme qui tombe sur le pixel
    std::array<float, 4> loadAt(const Dab& d, const TipFrame& frame, int x, int y) const;
    // Document 16 ou 32 bits, CMJN, Lab ou gris : la touche sur ses couches exactes ; amount : ce qui reste de la charge ;
    // first : premier tampon du trait ;
    // cover(ligne) calcule la couverture d'une ligne du tampon
    Rect dabExact(const DocumentColor& c, const Dab& d, Rect area, float amount, bool first, const std::function<void(int)>& cover);

    // Le trait se peint en flottants, sans la sélection, sur ses propres tuiles ; le calque reçoit à chaque tampon son mélange
    // avec les pixels d'avant, dans la proportion de la sélection. Ni l'arrondi ni la sélection ne se répètent ainsi d'un
    // tampon au suivant (PhotoCraft). Une copie du trait partage ces tuiles et ne recopie que celles qu'elle change.
    struct WorkTile {
        std::vector<float> px;
        std::shared_ptr<const NativePixels> before; // hors RVB 8 bits : la tuile d'avant le trait
    };
    struct WorkView;
    WorkView open(Rect r); // les tuiles sous ce rectangle du plan, prêtes à peindre

    Plane& target_;
    const Plane* sample_;
    MixerSettings m_;
    MixerState& state_;
    Rect bounds_;
    const Mask& selection_;
    bool lock_;
    BrushSettings brush_;
    BrushStroke dabs_; // ne peint pas : donne les tampons de chaque pas
    std::shared_ptr<const TextureImage> texture_;
    // Tableaux de travail d'un tampon, tous réécrits au suivant. Ils sont gardés, la mémoire d'un grand tampon coûte autant que
    // son calcul, et une copie du trait (la fin que montre le lissage) les partage : les deux ne peignent jamais en même temps
    struct Scratch {
        std::vector<float> shape; // couverture du tampon : la pointe, sa texture et son flux
    };
    std::shared_ptr<Scratch> scratch_ = std::make_shared<Scratch>();
    PenPose pen_{};
    struct First {
        float x, y, pressure;
        PenPose pen;
    };
    std::optional<First> first_; // comme BrushStroke::aimFirst
    float lastX_ = 0, lastY_ = 0, lastP_ = 1, spacing_ = 1, carry_ = 0, travelled_ = 0;
    double time_ = 0, timeAcc_ = 0;
    TileBuffer before_; // les pixels d'avant le trait
    std::unordered_map<uint64_t, std::shared_ptr<WorkTile>> work_;
    bool exact_ = false; // 16 ou 32 bits sans sélection : le calque tient lui-même les valeurs du trait
    bool hasLast_ = false;
    double walked_ = 0; // longueur du trait jusqu'à (lastX_, lastY_)
};

} // namespace img

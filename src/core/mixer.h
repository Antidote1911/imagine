// Outil Pinceau mélangeur (règles de PhotoCraft, crates/paint/src/mixer.rs) : la forme porte un réservoir de
// peinture (la couleur de premier plan) qui s'épuise le long du trait selon la Charge, et ramasse la couleur du
// calque sous elle selon l'Humidité ; le Mélange dose la part de la couleur ramassée dans ce qui est déposé, et le
// Flux la quantité déposée à chaque touche.
#pragma once

#include "layer.h"
#include "mask.h"

#include <array>
#include <optional>

namespace img {

constexpr float kMixerPickupRate = 0.25f;

// Longueur de trait (px) que la charge fournit avant de sécher, puis ce qu'il reste au-delà
float mixerSupplyLength(float load);
float mixerSupplyLeft(float load, float travelled);

struct MixerSettings {
    float wet = 0.5f, load = 0.5f, mix = 0.5f, flow = 1.0f; // 0..1
    bool loadAfterStroke = true, cleanAfterStroke = true;
};

// État de la forme entre les traits (couleurs en RVBA droit, 0..1)
struct MixerState {
    std::optional<std::array<float, 4>> reservoir; // peinture chargée
    float amount = 0;                              // part du réservoir qui reste
    std::optional<std::array<float, 4>> pickup;    // couleur ramassée sur le calque
    std::optional<std::array<float, 4>> color;     // couleur de premier plan du dernier chargement
    void load(std::array<float, 4> c)
    {
        reservoir = c;
        amount = 1;
    }
    void clean()
    {
        reservoir.reset();
        amount = 0;
        pickup.reset();
    }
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
        if (cleanAfter) clean();
        if (loadAfter) load(c);
        color = c;
    }
};

class MixerStroke {
public:
    // sample : où la forme ramasse la couleur (le calque cible, ou l'image fusionnée avec « Échantillonner tous les
    // calques ») ; nullptr : le calque cible
    MixerStroke(Plane& target, const Plane* sample, float size, float hardness, float spacing, MixerSettings m, MixerState& state, Rect bounds,
                const Mask& selection, bool lockTransparency);
    Rect begin(float x, float y);
    Rect lineTo(float x, float y);

private:
    Rect dab(float x, float y);

    Plane& target_;
    const Plane* sample_;
    float size_, hardness_, spacing_;
    MixerSettings m_;
    MixerState& state_;
    Rect bounds_;
    const Mask& selection_;
    bool lock_;
    float lastX_ = 0, lastY_ = 0, carry_ = 0, travelled_ = 0;
    bool hasLast_ = false;
    float dabX_ = 0, dabY_ = 0;
};

} // namespace img

// Outil Forme d'historique artistique (règles de PhotoCraft, crates/algo/src/art_history.rs) : le long du trait,
// des touches orientées lisent l'état d'historique source, tournées dans le sens du trait, et le peignent sur le
// calque. Le Style règle l'espacement, la dispersion, l'enroulement et la taille des touches ; la Zone règle
// l'espacement ; la Tolérance saute les touches qui partent d'un endroit encore proche de la source.
#pragma once

#include "layer.h"
#include "mask.h"
#include "pixelsource.h"

#include <cstdint>
#include <vector>

namespace img {

// Les styles de Photoshop dans l'ordre de son menu ; les deux « long » bouclés ne sont pas encore faits
enum class ArtStyle { TightShort, TightMedium, TightLong, LooseMedium, LooseLong, Dab, TightCurl, TightCurlLong, LooseCurl, LooseCurlLong };
bool artStyleDone(ArtStyle s);

struct ArtDab {
    float x = 0, y = 0, theta = 0, radius = 0, pressure = 1;
};

struct ArtHistorySettings {
    float size = 20;      // diamètre de la forme
    float hardness = 0;   // 0..1
    float opacity = 1;    // 0..1
    float area = 50;      // Zone, 0 à 500 px
    float tolerance = 0;  // 0..1
    ArtStyle style = ArtStyle::TightShort;
    uint32_t seed = 0xA7B157E0u;
    bool pressureSize = false, pressureOpacity = false;
    BlendMode mode = BlendMode::Normal;
};

// Touches d'un trait, posées le long des points (dans l'ordre)
std::vector<ArtDab> placeArtDabs(const std::vector<PointF>& points, const ArtHistorySettings& s);

// Un trait en cours : chaque point ajouté pose et peint les touches nouvelles (une touche voit les précédentes)
class ArtHistoryStroke {
public:
    ArtHistoryStroke(Plane& target, Plane source, ArtHistorySettings s, Rect bounds, const Mask& selection, bool lockTransparency);
    // La première touche prend le sens du trait : elle est posée au premier mouvement, ou par finish() pour un clic
    void begin(float x, float y, float pressure = 1);
    Rect add(float x, float y, float pressure = 1);
    Rect finish();
    Rect dirty() const { return dirty_; }

private:
    Rect stamp(const ArtDab& d);
    Rect stampExact(const ArtDab& d, Rect area, const DocumentColor& c); // sur les couches exactes du document
    Rect placeDab(float x, float y, float tx, float ty, float pressure);

    Plane& target_;
    Plane source_;
    ArtHistorySettings s_;
    Rect bounds_;
    const Mask& selection_;
    bool lock_;
    PixelSource read_; // la source, dans les valeurs du document peint
    float spacing_ = 1, radius_ = 1;
    float lastX_ = 0, lastY_ = 0, carry_ = 0, initialPressure_ = 1;
    uint32_t index_ = 0;
    bool started_ = false;
    Rect dirty_{};
};

} // namespace img

// Plages de fusion par courbes (Imagine, d'après les « Blend Ranges » d'Affinity, sans équivalent dans PhotoCraft) : des courbes
// qui multiplient l'opacité d'un calque selon la valeur de son image, ou de ce qui est dessous, pixel par pixel.
//
// Règles :
// - deux courbes, « ce calque » et « dessous », pour l'ensemble et pour chaque couche du document. Les parts se multiplient, avec
//   celles des curseurs de Fusionner si (BlendRange), qui gardent leurs propres règles. Le résultat remplace le calque, ses
//   effets et ses calques écrêtés comme le font les curseurs : à 0, ce qui était dessous revient ; sous un calque
//   transparent, ou là où le calque l'est, il n'y a pas de valeur à lire et la courbe ne change rien ;
// - entrée et sortie de 0 à 1, lues dans une table de 256 niveaux, entre lesquels la valeur est interpolée : la même courbe agit
//   pareil en 8, 16 et 32 bits. Une courbe est une spline, comme celle des Courbes, ou une ligne brisée (linear). Au-delà de ses
//   points extrêmes, elle garde leur valeur ;
// - ensemble : 0,30 R + 0,59 V + 0,11 B, le gris des curseurs. Un document CMJN ou Lab passe par sa conversion en RVB ; la courbe
//   garde ainsi son sens dans tous les modes ;
// - couches : R, V et B d'un document RVB ; quantité d'encre de C, M, J et N, 0 sans encre et 1 encre pleine ; en Lab, L (0 noir,
//   1 blanc), puis a et b, de 0 (vert, bleu) à 1 (magenta, jaune), le neutre étant à 128/255. Une image en gris n'a que l'ensemble ;
// - document 32 bits en lumière linéaire (RVB et gris) : la valeur est recodée par la courbe du sRVB et bornée à 1, comme pour un
//   masque dynamique (dynamicmask.h) ;
// - une courbe de couche n'agit que dans la famille de modes où elle a été faite (mode) : ailleurs elle dort. Un changement de mode
//   la fige d'abord dans un masque, pour garder l'image ;
// - un document CMJN qui se mélange encre par encre reste dans ses encres, et la courbe lit les vraies ; s'il se compose en RVB
//   (calque de filtre, mode Teinte…), les encres lues sont celles de la conversion, comme à l'aplatissement. De même pour Lab ;
// - un groupe en passe-transmission qui a une courbe est isolé.
#pragma once

#include "adjust.h"
#include "color.h"

#include <array>
#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img {

class Document;
struct BlendRange;

struct BlendCurve {
    CurvePoints points;  // valeur → part gardée de l'opacité ; vide : sans effet
    bool linear = false; // ligne brisée au lieu d'une spline

    static constexpr size_t kMaxPoints = 256;
    bool valid() const;                    // aucun point, ou de 2 à 256, finis et de 0 à 1
    std::array<float, 256> table() const;  // sans point : 1 partout
    bool operator==(const BlendCurve&) const = default;
};

struct BlendCurveSet {
    static constexpr size_t kChannels = 5; // l'ensemble, puis jusqu'à quatre couches
    enum Side : size_t { ThisLayer, Below };
    ColorMode mode = ColorMode::Rgb;       // la famille de modes de ses couches : Rgb, Grayscale, Cmyk ou Lab
    std::array<std::array<BlendCurve, 2>, kChannels> curves;
    bool valid() const;
    bool operator==(const BlendCurveSet&) const = default;
};

// La famille d'un mode, et ses couches qui ont une courbe à elles
ColorMode blendCurveFamily(ColorMode m);
int blendCurveChannels(ColorMode m);

// Les courbes d'un calque, prêtes à lire et partagées entre ses copies ; faux s'il n'en a pas. Une courbe qui vaut 1 partout n'est
// pas gardée.
class BlendCurves {
public:
    using Table = std::array<float, 256>;
    BlendCurves() = default;
    explicit BlendCurves(BlendCurveSet set); // valide
    explicit operator bool() const { return made_ != nullptr; }
    const BlendCurveSet& set() const;
    bool active(ColorMode m) const; // au moins une agit dans un document de ce mode
    bool active(ColorMode m, BlendCurveSet::Side side) const;
    bool channels(ColorMode m) const; // une courbe de couche agit
    const Table* table(size_t channel, size_t side, ColorMode m) const; // nulle : sans effet
    BlendCurves without(bool whole, bool channels) const;               // sans l'ensemble, sans les couches
    bool operator==(const BlendCurves& o) const { return made_ == o.made_ || (made_ && o.made_ && made_->set == o.made_->set); }

private:
    struct Made {
        BlendCurveSet set;
        std::array<std::array<bool, 2>, BlendCurveSet::kChannels> used{};
        std::array<std::array<Table, 2>, BlendCurveSet::kChannels> tables{};
    };
    std::shared_ptr<const Made> made_;
};

// Les courbes d'un côté dans un document de ce mode
class BlendCurveReader {
public:
    BlendCurveReader(const BlendCurves& c, ColorMode m, size_t side);
    bool any() const { return whole_ || channels_; }
    bool whole() const { return whole_ != nullptr; }
    bool channels() const { return channels_ != 0; }
    // gray et les couches sur 0 à 255 ; une valeur non finie vaut 0
    float weight(float gray, const float* channel) const
    {
        float k = whole_ ? at(*whole_, gray) : 1.f;
        for (int c = 0; c < channels_; ++c)
            if (channel_[static_cast<size_t>(c)]) k *= at(*channel_[static_cast<size_t>(c)], channel[c]);
        return k;
    }

private:
    static float at(const BlendCurves::Table& t, float v)
    {
        if (!(v > 0.f)) return t[0];
        if (v >= 255.f) return t[255];
        const auto i = static_cast<size_t>(v);
        return t[i] + (t[i + 1] - t[i]) * (v - static_cast<float>(i));
    }
    const BlendCurves::Table* whole_ = nullptr;
    std::array<const BlendCurves::Table*, BlendCurveSet::kChannels - 1> channel_{};
    int channels_ = 0; // jusqu'à la dernière qui agit
};

bool hasBlendCurves(const Document& doc);

// Les curseurs qui valent exactement cette table, s'il y en a ; levels : document RVB 8 bits (BlendRange::weight)
std::optional<BlendRange> blendRangeOf(const BlendCurves::Table& t, bool levels);

// Pour un fichier qui ne connaît que les curseurs (PSD, TIFF) : chaque courbe devient des curseurs si elle s'y ramène
// exactement ; sinon ce qu'elle garde de l'image d'aujourd'hui va dans le masque du calque ou, quand un masque ne donnerait
// pas le même résultat, dans celui d'un groupe mis autour de lui. Rend les avertissements : calque et texte
std::vector<std::pair<std::string, std::string>> foldBlendCurves(Document& doc);
// Avant un changement de mode : les courbes de couches qui n'auraient plus de sens se figent dans un masque
void freezeChannelCurves(Document& doc, ColorMode to);

// Les courbes en une suite de nombres, pour une étape d'action ; rien si les nombres n'en sont pas
std::vector<double> blendCurveNumbers(const BlendCurves& c);
std::optional<BlendCurves> blendCurvesFrom(const double* v, size_t n);

} // namespace img

// Modèles de couleur, profondeurs et conversions gérées par profil ICC.
//
// Règles de PhotoCraft (crates/color, crates/cms) : le CMJN passe par un profil ICC (celui du document, sinon le
// profil couché intégré) en colorimétrie relative avec compensation du point noir ; le Lab suit les formules exactes
// en D50 ; un gris v vaut la couleur sRVB (v, v, v). Les profils sont lus et évalués par LittleCMS ; le point noir et
// les tables d'interpolation sont ceux de PhotoCraft, pour donner les mêmes valeurs.
#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace img {

// Image › Mode
enum class ColorMode : uint8_t { Bitmap, Grayscale, Indexed, Rgb, Cmyk, Lab, Multichannel, Duotone };
// Image › Mode › 8, 16 ou 32 bits par couche
enum class SampleType : uint8_t { U8, U16, F32 };

// Nombre de couches de couleur gardées : Couleurs indexées est gardé en RVB, Bitmap en gris
constexpr int colorChannels(ColorMode m)
{
    switch (m) {
    case ColorMode::Bitmap:
    case ColorMode::Grayscale:
    case ColorMode::Duotone: return 1;
    case ColorMode::Cmyk: return 4;
    default: return 3;
    }
}
constexpr int sampleBytes(SampleType s) { return s == SampleType::U8 ? 1 : s == SampleType::U16 ? 2 : 4; }

// Format des pixels d'un document ; les calques ont toujours une couche alpha après leurs couleurs
struct PixelFormat {
    ColorMode mode = ColorMode::Rgb;
    SampleType sample = SampleType::U8;
    bool coverage = false; // masque de fusion ou couche alpha : un gris qui n'est pas une couleur (ni gamma, ni lumière linéaire)
    constexpr int colors() const { return colorChannels(mode); }
    constexpr int channels() const { return colors() + 1; }
    constexpr int pixelBytes() const { return channels() * sampleBytes(sample); }
    // Les pixels RVBA 8 bits suffisent à le décrire
    constexpr bool plainRgb8() const { return sample == SampleType::U8 && (mode == ColorMode::Rgb || mode == ColorMode::Indexed); }
    bool operator==(const PixelFormat&) const = default;
};

// Échantillons normalisés : 0 à 1 sur 8 et 16 bits, la valeur telle quelle sur 32 bits
// (écrits ici : lus et écrits par millions, ils se fondent dans la boucle de l'appelant)
inline float readSample(const uint8_t* bytes, SampleType s, int index)
{
    if (s == SampleType::U8) return static_cast<float>(bytes[index]) / 255.f;
    if (s == SampleType::U16) {
        uint16_t v;
        std::memcpy(&v, bytes + static_cast<size_t>(index) * 2, 2);
        return static_cast<float>(v) / 65535.f;
    }
    float v;
    std::memcpy(&v, bytes + static_cast<size_t>(index) * 4, 4);
    return v;
}
inline void writeSample(uint8_t* bytes, SampleType s, int index, float v)
{
    const auto unit = [](float x) { return x < 0.f || std::isnan(x) ? 0.f : x > 1.f ? 1.f : x; };
    if (s == SampleType::U8) bytes[index] = static_cast<uint8_t>(unit(v) * 255.f + 0.5f);
    else if (s == SampleType::U16) {
        const auto q = static_cast<uint16_t>(unit(v) * 65535.f + 0.5f);
        std::memcpy(bytes + static_cast<size_t>(index) * 2, &q, 2);
    } else std::memcpy(bytes + static_cast<size_t>(index) * 4, &v, 4);
}

// ---------------------------------------------------------------- formules sans profil
float srgbToLinear(float v);
float linearToSrgb(float v);
// Une composante dans un descripteur ou un texte PSD : codée en sRVB de 0 à 1 ; au-delà, la valeur même du pixel d'un
// document 32 bits, comme dans PhotoCraft. Les couleurs d'Imagine restent codées en sRVB (étendu) partout.
float toPsdComponent(float coded);
float fromPsdComponent(float v);
std::array<float, 3> srgbToLab(const std::array<float, 3>& rgb); // L 0 à 100, a et b signés
std::array<float, 3> labToSrgb(const std::array<float, 3>& lab);
inline float rgbToGray(const std::array<float, 3>& c) { return 0.299f * c[0] + 0.587f * c[1] + 0.114f * c[2]; }

// ---------------------------------------------------------------- profils
enum class IccSpace : uint8_t { Rgb, Cmyk, Gray, Lab, Other };
enum class RenderingIntent : uint8_t { Perceptual, RelativeColorimetric, Saturation, AbsoluteColorimetric };

class IccProfile {
public:
    ~IccProfile();
    IccProfile(const IccProfile&) = delete;
    IccProfile& operator=(const IccProfile&) = delete;
    // nullptr si les octets ne sont pas un profil lisible. Les mêmes octets rendent le même profil (cache).
    static std::shared_ptr<const IccProfile> parse(const std::vector<uint8_t>& bytes);
    // Profil intégré par son nom : srgb, display-p3, adobe-rgb-compat, prophoto-compat, rec2020, aces-cg, linear-srgb,
    // coated-cmyk, coated-fogra39, sgray, gray-gamma-2.2, gray-gamma-1.8, dot-gain-10-approx…, lab-d50
    static std::shared_ptr<const IccProfile> builtin(const std::string& id);
    static std::vector<std::string> builtinIds();

    IccSpace space() const { return space_; }
    int channels() const { return channels_; }
    const std::string& description() const { return description_; }
    const std::vector<uint8_t>& bytes() const { return bytes_; }
    bool isOutputCapable() const { return output_; } // peut servir de destination
    uint64_t hash() const { return hash_; }
    // Profil à matrice (ou à courbe de gris), sans tables ; ses courbes sont-elles toutes linéaires, ou la même ?
    bool matrixShaper() const { return !lut_ && (curves_ == 3 || (curves_ == 1 && space_ == IccSpace::Gray)); }
    bool linear() const { return linear_; }
    bool sameCurves() const { return sameCurves_; }
    float grayGamma() const { return grayGamma_; } // exposant d'un profil gris fait de cette seule puissance, sinon 0
    // Valeur linéaire de v (0 à 1) par la courbe de la couche channel
    float decode(int channel, float v) const;

private:
    friend class ColorTransform;
    friend std::shared_ptr<const IccProfile> withCurve(const std::shared_ptr<const IccProfile>& p, bool linear, const std::string& description);
    IccProfile() = default;
    void* handle_ = nullptr; // cmsHPROFILE
    std::vector<uint8_t> bytes_;
    std::string description_;
    IccSpace space_ = IccSpace::Other;
    int channels_ = 0;
    int versionMajor_ = 2;
    bool lut_ = false; // profil à tables (AToB), et non à matrice et courbes
    bool output_ = false;
    uint64_t hash_ = 0;
    std::array<void*, 3> curve_{}; // cmsToneCurve, tenues par handle_
    int curves_ = 0;
    bool linear_ = false, sameCurves_ = false;
    float grayGamma_ = 0;
};
using IccProfilePtr = std::shared_ptr<const IccProfile>;

// Les deux profils donnent-ils les mêmes couleurs (à ΔE 0,5 près, sur une grille) ? Le sRVB de Photoshop et le profil
// intégré diffèrent en octets, pas en couleurs.
bool sameColors(const IccProfilePtr& a, const IccProfilePtr& b);
// Le profil avec des courbes linéaires, ou celle du sRVB, et sans ses tables ; nullptr s'il n'a pas de courbes
IccProfilePtr withCurve(const IccProfilePtr& p, bool linear, const std::string& description);
// Gris en lumière linéaire (documents 32 bits)
IccProfilePtr linearGray();
// RVB en lumière linéaire d'après ses primaires et son blanc : x et y du rouge, du vert, du bleu et du blanc. Le profil intégré
// quand elles sont les siennes (sRVB, ACEScg) ; nullptr si elles ne décrivent aucun espace
IccProfilePtr linearRgb(const std::array<float, 8>& xy);

// Conversion d'un profil à un autre. Les valeurs sont normalisées de 0 à 1 (Lab : L / 100, (a + 128) / 255).
class ColorTransform {
public:
    ~ColorTransform();
    ColorTransform(const ColorTransform&) = delete;
    ColorTransform& operator=(const ColorTransform&) = delete;
    // nullptr si les deux profils ne peuvent pas être reliés ; les conversions déjà faites sont gardées
    static std::shared_ptr<const ColorTransform> make(const IccProfilePtr& src, const IccProfilePtr& dst,
                                                      RenderingIntent intent = RenderingIntent::RelativeColorimetric, bool blackPoint = true);
    int inputs() const { return inputs_; }
    int outputs() const { return outputs_; }
    void exact(const float* in, float* out) const; // calcul exact, sans borne à la sortie
    void fast(const float* in, float* out) const;  // par les tables : ce qu'emploient les pixels
    // Luminance (Y) du point noir d'un profil
    static double blackPoint(const IccProfile& p, RenderingIntent intent);

private:
    ColorTransform() = default;
    void pcs(const float* in, double xyz[3]) const; // entrée vers XYZ, point noir compensé
    void interpolate(const float* in, float* out) const;
    const float* whiteFor(const float* in) const;
    IccProfilePtr src_, dst_;
    void* toXyz_ = nullptr;   // cmsHTRANSFORM
    void* fromXyz_ = nullptr;
    int inputs_ = 0, outputs_ = 0;
    std::array<double, 3> scale_{1, 1, 1}, offset_{0, 0, 0};
    std::vector<float> curvesIn_;   // profil source à matrice : 3 tables de 4097 valeurs
    std::array<float, 9> matrix_{}; // du RVB linéaire de la source à celui de la destination
    std::array<float, 3> shift_{};
    std::array<double, 9> toLinear_{}; // de XYZ au RVB linéaire de la destination
    std::vector<float> curvesOut_;  // destination à matrice : 3 tables inverses, indexées par la racine quatrième
    std::vector<float> grid_;       // table à 3 ou 4 entrées
    int gridSize_ = 0;
    std::array<float, 4> whiteIn_{}, whiteOut_{};
    bool white_ = false;
};
using ColorTransformPtr = std::shared_ptr<const ColorTransform>;

// Profil CMJN d'un document, relié au sRVB dans les deux sens ; nullptr : le profil couché intégré
struct CmykSpace {
    ColorTransformPtr toSrgb, fromSrgb;
    uint64_t id = 0;
};
std::shared_ptr<const CmykSpace> cmykSpaceFor(const IccProfilePtr& profile);

std::array<float, 3> cmykToRgb(const std::array<float, 4>& c, const CmykSpace* space = nullptr);
std::array<float, 4> rgbToCmyk(const std::array<float, 3>& c, const CmykSpace* space = nullptr);

// Un pixel (couleurs puis alpha, non prémultiplié) vers sRVB + alpha, et retour
std::array<float, 4> pixelToRgba(PixelFormat f, const float* px, const CmykSpace* space = nullptr);
void pixelFromRgba(PixelFormat f, const std::array<float, 4>& rgba, float* px, const CmykSpace* space = nullptr);

} // namespace img

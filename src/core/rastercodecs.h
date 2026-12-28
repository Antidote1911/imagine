// Petits formats d'images à plat de PhotoCraft (craft image-codecs, craft-dds, crates/io/src/flat.rs) : Targa, DDS, QOI,
// FITS, DICOM, DPX, Cineon, Amiga IFF/ILBM, PCX et Netpbm (PBM, PGM, PPM, PAM, PFM). Chaque décodeur rend une
// RasterImage, la même forme que l'Image de craft ; les adaptateurs du bas en font une FlatImage (core/imagefile.h).
// Ne dépend que de la bibliothèque standard.
#pragma once

#include "textmetadata.h"

#include <cstdint>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace img {

struct FlatImage;

// Limites de craft (Limits::default) : un côté de 2^18 pixels au plus, 2^30 pixels, 8 Gio de pixels ; faux avec la
// raison. bytesPerPixel : octets d'un pixel décodé
inline bool rasterSizeOk(int64_t width, int64_t height, int64_t bytesPerPixel, std::string& error)
{
    if (width <= 0 || height <= 0) {
        error = "L'image n'a pas de pixels.";
        return false;
    }
    if (width > (1 << 18) || height > (1 << 18) || width * height > (int64_t(1) << 30) || width * height * bytesPerPixel > (int64_t(8) << 30)) {
        error = "Image trop grande (" + std::to_string(width) + " × " + std::to_string(height) + " pixels).";
        return false;
    }
    return true;
}

// Image de craft : échantillons entrelacés (RVBARVBA…), ligne par ligne de haut en bas, dans l'ordre des octets de la
// machine. Entiers non signés de 0 au maximum, flottants nominalement de 0 à 1. L'alpha, s'il y en a, est le dernier
// et n'est pas prémultiplié. CMJN : quantités d'encre (0 : pas d'encre).
struct RasterImage {
    enum class Layout : uint8_t { Gray, GrayA, Rgb, Rgba, Cmyk, CmykA };
    enum class Sample : uint8_t { U8, U16, F32 };
    int width = 0, height = 0;
    Layout layout = Layout::Rgb;
    Sample sample = Sample::U8;
    std::vector<uint8_t> data;
    TextMetadata textMetadata;
    std::vector<std::string> warnings; // ce que la lecture a laissé de côté (images en plus…)
    double dpi = 0;                    // résolution que dit le fichier (PCX), 0 : rien

    static int channels(Layout l)
    {
        switch (l) {
        case Layout::Gray: return 1;
        case Layout::GrayA: return 2;
        case Layout::Rgb: return 3;
        case Layout::Rgba:
        case Layout::Cmyk: return 4;
        case Layout::CmykA: return 5;
        }
        return 1;
    }
    static int sampleBytes(Sample s) { return s == Sample::U8 ? 1 : s == Sample::U16 ? 2 : 4; }
    int channels() const { return channels(layout); }
    bool hasAlpha() const { return layout == Layout::GrayA || layout == Layout::Rgba || layout == Layout::CmykA; }
    size_t pixelBytes() const { return static_cast<size_t>(channels()) * static_cast<size_t>(sampleBytes(sample)); }
    size_t rowBytes() const { return static_cast<size_t>(width) * pixelBytes(); }
    size_t samples() const { return static_cast<size_t>(width) * static_cast<size_t>(height) * static_cast<size_t>(channels()); }
    // Réserve data (à zéro) ; faux si la taille est refusée (limites de craft, voir rasterSizeOk)
    bool allocate(int w, int h, Layout l, Sample s)
    {
        std::string why;
        if (!rasterSizeOk(w, h, int64_t(channels(l)) * sampleBytes(s), why)) return false;
        try {
            data.assign(static_cast<size_t>(w) * static_cast<size_t>(h) * static_cast<size_t>(channels(l)) * static_cast<size_t>(sampleBytes(s)), 0);
        } catch (...) {
            return false;
        }
        width = w;
        height = h;
        layout = l;
        sample = s;
        textMetadata.clear();
        return true;
    }
    // Échantillon i (compté sur toute l'image) en 16 bits ou en flottant, dans l'ordre de la machine
    uint16_t u16(size_t i) const
    {
        uint16_t v;
        std::memcpy(&v, data.data() + i * 2, 2);
        return v;
    }
    void setU16(size_t i, uint16_t v) { std::memcpy(data.data() + i * 2, &v, 2); }
    float f32(size_t i) const
    {
        float v;
        std::memcpy(&v, data.data() + i * 4, 4);
        return v;
    }
    void setF32(size_t i, float v) { std::memcpy(data.data() + i * 4, &v, 4); }
};

// ---------------------------------------------------------------- formats
enum class RasterFormat : uint8_t { None, Targa, Dds, Qoi, Fits, Dicom, Dpx, Cineon, Iff, Pcx, Netpbm };

// D'après la signature (Targa n'en a pas : None)
RasterFormat rasterFormatOf(const std::vector<uint8_t>& head);
// D'après l'extension, en minuscules sans point (« tga », « fit », « pgm »…)
RasterFormat rasterFormatForSuffix(const std::string& suffix);
const char* rasterFormatName(RasterFormat f); // « Targa », « DDS »…
bool rasterWritable(RasterFormat f);          // PCX, QOI et DICOM ne sont que lus (Enregistrer sous de PhotoCraft)

// Chaque décodeur rend faux avec la raison en français
bool decodeTga(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
bool decodeQoi(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
bool decodePcx(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
bool decodePnm(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
bool decodeIff(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
bool decodeFits(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
// Sans rappel, lit la première image. Sinon, le rappel reçoit l'indice à partir de zéro
// et le nombre d'images. Il peut consulter out jusqu'au prochain appel et interrompre la lecture.
bool decodeDicom(const std::vector<uint8_t>& file, RasterImage& out, std::string& error,
                 const std::function<bool(size_t, size_t)>& frame = {});
// En DDS, chaque texture ou face est suivie de ses niveaux de mip. Sans rappel,
// seule la première surface est produite. Le rappel peut interrompre la lecture.
struct DdsSurface {
    size_t index, count;
    uint32_t item, arraySize;
    int face; // -1 pour une texture plane, sinon +X, -X, +Y, -Y, +Z, -Z de 0 à 5
};
bool decodeDds(const std::vector<uint8_t>& file, RasterImage& out, std::string& error,
               const std::function<bool(const DdsSurface&)>& surface = {});
bool decodeDpx(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);
bool decodeCineon(const std::vector<uint8_t>& file, RasterImage& out, std::string& error);

// Encodeurs : l'image dans une disposition et une profondeur que le format garde (sinon vide, avec la raison)
std::vector<uint8_t> encodeTga(const RasterImage& image, std::string& error, bool rle = true, bool rgb555 = false);
std::vector<uint8_t> encodePnm(const RasterImage& image, std::string& error);  // P5, P6, P7 (PAM) ou PFM selon l'image
std::vector<uint8_t> encodeIff(const RasterImage& image, std::string& error);  // ILBM 24 plans (+ masque), RVB ou RVBA 8 bits
std::vector<uint8_t> encodeFits(const RasterImage& image, std::string& error); // gris ou RVB, 8, 16 ou 32 bits flottants

enum class DdsCompression : uint8_t { None, Bc1, Bc2, Bc3, Bc4, Bc5 };
struct DdsOptions {
    DdsCompression compression = DdsCompression::None;
    bool mipmaps = false;
};
// Gris, gris + alpha, RVB ou RVBA 8 bits (une compression par blocs prend la disposition qu'elle garde)
std::vector<uint8_t> encodeDds(const RasterImage& image, const DdsOptions& options, std::string& error);
// bits : 0 suit l'image (8 pour 8 bits, 16 sinon), ou 8, 10, 12, 16 ; gris, RVB ou RVBA
std::vector<uint8_t> encodeDpx(const RasterImage& image, int bits, std::string& error);
bool keepsCodes(const RasterImage& image, int bits); // 16 bits : chaque valeur est déjà un code de cette profondeur
std::vector<uint8_t> encodeCineon(const RasterImage& image, std::string& error); // gris ou RVB, 10 bits

// ---------------------------------------------------------------- fichiers
// Le fichier en image à plat : un Targa RVBA s'ouvre opaque avec sa couche « Alpha 1 » (Photoshop, PhotoCraft
// tga_alpha_to_channel)
bool rasterToFlat(RasterFormat format, RasterImage& raster, FlatImage& out, std::string& error);
bool decodeRasterFile(RasterFormat format, const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
// Une image préparée par forFile (8 ou 16 bits encodés, ou 32 bits en lumière linéaire), extras : ses couches alpha
// (hors tons directs). Targa et DDS prennent la couche alpha s'il n'y en a qu'une (PhotoCraft tga_image, dds_image).
// warnings reçoit ce qui n'a pas été gardé.
// Les boîtes Options Targa et Options DDS de PhotoCraft (targa_options_ui, dds_options_ui)
struct RasterWriteOptions {
    // Targa RVB, Résolution : 16 (RVB 5:5:5) ou 24 (couleurs seules sur blanc), 32 (un alpha : la couche
    // alpha s'il n'y en a qu'une, sinon la transparence, sinon opaque) ; 0 : 32 avec une couche alpha ou de la
    // transparence, 24 sinon (PhotoCraft tga_image). Un Targa en gris reste en gris.
    int tgaBits = 0;
    DdsOptions dds; // DDS : compression et mipmaps
    bool tgaRle = true;
    // -1 : choix de PhotoCraft, 0 : transparence des calques, 1 et plus : rang dans les couches alpha.
    int ddsAlpha = -1;
    int dpxBits = 0; // DPX : 8, 10, 12 ou 16 bits par valeur ; 0 : 8 pour une image de 8 bits, 16 sinon
};
std::vector<uint8_t> encodeRasterFile(RasterFormat format, const FlatImage& image, std::string& error, std::vector<std::string>* warnings = nullptr,
                                      const RasterWriteOptions& options = {});

} // namespace img

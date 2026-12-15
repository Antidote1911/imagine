// Images à plat dans leur format d'origine : TIFF, OpenEXR et Radiance HDR (règles de PhotoCraft, craft image-codecs et
// crates/io/src/flat.rs), et le passage du document à l'image et retour sans perdre la profondeur ni le profil.
// PNG, JPEG et les autres formats sont lus et écrits par Qt (src/ui/imageio.h) à partir de la même image.
#pragma once

#include "document.h"

#include <cstdint>
#include <string>
#include <vector>

namespace img {

struct FlatImage {
    int width = 0, height = 0;
    PixelFormat format;
    bool alpha = false;       // la transparence vient du fichier (sinon tout est opaque)
    std::vector<uint8_t> px;  // couleurs puis alpha non prémultiplié, entrelacés (même forme que NativePixels) ; CMJN en encre
    std::vector<uint8_t> icc; // profil tel que dans le fichier, vide : sans profil
    double dpi = 0;           // 0 : le fichier n'en dit rien
    std::shared_ptr<const ColorTable> table;
    struct Extra {
        std::string name; // vide : « Alpha 1 »…
        std::vector<uint8_t> a;
    };
    std::vector<Extra> extras; // couches alpha du fichier, 8 bits
    std::vector<std::string> warnings;

    size_t pixels() const { return static_cast<size_t>(width) * static_cast<size_t>(height); }
    // Réserve px ; faux si la taille est refusée
    bool allocate(int w, int h, PixelFormat f);
    uint8_t* at(size_t i) { return px.data() + i * static_cast<size_t>(format.pixelBytes()); }
    const uint8_t* at(size_t i) const { return px.data() + i * static_cast<size_t>(format.pixelBytes()); }
    bool opaque() const; // aucun pixel transparent
    void turnUpright(int orientation); // orientation EXIF 1 à 8 : remet l'image à l'endroit
};

// ---------------------------------------------------------------- fichiers
enum class TiffCompression : uint8_t { None, Lzw, Deflate, PackBits };
// Rendent faux avec la raison en français. Les flottants de 16 bits s'ouvrent en 32 bits.
bool decodeTiff(const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
bool decodeHdr(const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
bool decodeExr(const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
bool isTiff(const std::vector<uint8_t>& file);
bool isHdr(const std::vector<uint8_t>& file);
bool isExr(const std::vector<uint8_t>& file);
std::vector<uint8_t> encodeTiff(const FlatImage& image, TiffCompression compression = TiffCompression::None);
// RVB ou gris en 32 bits seulement (voir forFile)
std::vector<uint8_t> encodeHdr(const FlatImage& image);
std::vector<uint8_t> encodeExr(const FlatImage& image);
// PNG gris avec transparence, 8 ou 16 bits : le seul que Qt ne sait pas écrire (il en ferait du RVB)
std::vector<uint8_t> encodeGrayAlphaPng(const FlatImage& image);

// ---------------------------------------------------------------- document
// Un seul calque : Arrière-plan si l'image est opaque, sinon « Calque 0 » (noms donnés par l'appelant)
Document documentFromFlat(const FlatImage& image, const std::string& background, const std::string& layer);

// Image fusionnée dans le format du document, alpha droit. Le seul endroit qui la demande : un document d'un calque
// simple rend ses valeurs telles quelles, sinon la composition exacte si elle existe, ou l'image 8 bits.
void mergedNative(const Document& doc, Rect r, float* out);
FlatImage flatFromDocument(const Document& doc);

// Ce qu'un format de fichier sait garder
struct FileTraits {
    bool cmyk = false, lab = false, alpha = true, icc = true;
    bool deep16 = false, deep32 = false;
    bool linear = false; // OpenEXR et HDR : lumière linéaire sRVB en 32 bits
    bool palette = false;
};
// L'image prête à écrire (PhotoCraft prepare_flat) : un document sans profil est étiqueté, un mode que le format ne sait
// pas garder passe en sRVB, la transparence non gardée est posée sur du blanc, un format sans profil reçoit du sRVB
FlatImage forFile(const Document& doc, FileTraits traits);
// Étapes, employées aussi par les exports
bool convertFlatToSrgb(FlatImage& image); // en sRVB 8 ou 16 bits (gris : sGray) ; faux : déjà là
void matteOverWhite(FlatImage& image);
void toSample(FlatImage& image, SampleType s); // profondeur seule (32 bits : lumière linéaire, voir linearLight)

} // namespace img

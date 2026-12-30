// Images à plat dans leur format d'origine : TIFF, OpenEXR et Radiance HDR (règles de PhotoCraft, craft image-codecs et
// crates/io/src/flat.rs), et le passage du document à l'image et retour sans perdre la profondeur ni le profil.
// PNG, JPEG et les autres formats passent par src/ui/imageio.h.
#pragma once

#include "document.h"
#include "filestream.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace img {

struct FlatImage {
    int width = 0, height = 0;
    PixelFormat format;
    bool alpha = false;       // la transparence vient du fichier (sinon tout est opaque)
    std::vector<uint8_t> px;  // couleurs puis alpha non prémultiplié, entrelacés (même forme que NativePixels) ; CMJN en encre
    std::vector<uint8_t> icc; // profil tel que dans le fichier, vide : sans profil
    bool ownPrimaries = false; // OpenEXR qui déclare ses primaires : icc les décrit, la préférence ACEScg ne vaut pas (PhotoCraft #4908)
    double dpi = 0;           // 0 : le fichier n'en dit rien
    std::vector<Guide> guides; // ceux des ressources Photoshop d'un TIFF
    MeasurementScale scale;    // échelle de mesure, dans les ressources Photoshop d'un TIFF (PhotoCraft #17416)
    std::shared_ptr<const ColorTable> table;
    std::shared_ptr<const Mask> indices; // Couleurs indexées : l'entrée notée de chaque pixel, si le document la connaît
    struct Extra {
        std::string name; // vide : « Alpha 1 »…
        std::vector<float> a; // 0 à 1
    };
    std::vector<Extra> extras; // couches alpha du fichier
    std::string xmp; // paquet XMP à écrire dans un TIFF (balise 700), un JPEG XL, un JPEG 2000 ou un AVIF
    std::vector<uint8_t> exif; // bloc EXIF de la photo, à écrire dans un TIFF, un JPEG XL, un JPEG 2000 ou un AVIF (exif.h)
    TextMetadata textMetadata;
    std::vector<std::string> warnings;

    size_t pixels() const { return static_cast<size_t>(width) * static_cast<size_t>(height); }
    // Réserve px ; faux si la taille est refusée
    bool allocate(int w, int h, PixelFormat f);
    uint8_t* at(size_t i) { return px.data() + i * static_cast<size_t>(format.pixelBytes()); }
    const uint8_t* at(size_t i) const { return px.data() + i * static_cast<size_t>(format.pixelBytes()); }
    bool opaque() const; // aucun pixel transparent
    void turnUpright(int orientation); // orientation EXIF 1 à 8 : remet l'image à l'endroit
    void setRows(int y, const FlatImage& band); // pose les rangées d'une bande, à partir de y
    FlatImage described() const; // tout sauf les pixels, dont ceux des couches alpha
};
// Une image à plat donnée par bandes, pour ne pas la garder entière : head la décrit, sans pixels ; rows remplit out de n
// rangées à partir de y (pixels et couches alpha), faux faute de mémoire
struct FlatBands {
    FlatImage head;
    std::function<bool(int y, int n, FlatImage& out)> rows;
    FlatImage whole() const; // sans pixels en cas d'échec
};
FlatBands bandsOf(const FlatImage& image); // l'image doit vivre autant

// Une image reçue au fil du décodage : begin la décrit, sans pixels, puis add donne ses bandes, de haut en bas. Faux : arrêter
struct FlatSink {
    std::function<bool(const FlatImage& head)> begin;
    std::function<bool(const FlatImage& band)> add;
};
// Résolutions horizontale et verticale (ppp) différentes : le document garde la première, dit à l'ouverture (PhotoCraft #1018)
std::optional<std::string> unequalResolution(double x, double y);
FlatSink wholeSink(FlatImage& out); // l'image entière dans out, qui doit vivre autant

// Rangées écrites dans un ordre quelconque ; chaque bande part au puits dès qu'elle est complète et
// que celles du dessus sont parties. Les pixels jamais écrits valent zéro, ou l'opaque si l'image n'a pas d'alpha.
class FlatRows {
public:
    FlatRows(const FlatImage& head, const FlatSink& to);
    uint8_t* row(int y);            // nul : bande déjà partie, ou mémoire refusée
    void wrote(int y, int pixels);  // autant de pixels de la rangée y sont écrits
    bool finish();                  // les bandes incomplètes partent aussi ; faux si une bande a été refusée
private:
    struct Band {
        std::unique_ptr<FlatImage> image;
        int64_t left = 0;
    };
    bool prepare(size_t i);
    void send(bool all);
    FlatImage head_;
    const FlatSink& to_;
    std::vector<Band> bands_;
    size_t next_ = 0;
    bool ok_ = true;
};
constexpr int kFlatBand = 256;
// Rangées à demander à la fois : un multiple de kFlatBand, plus grand pour une image étroite, afin d'occuper tous les cœurs
int bandRows(const FlatImage& head);

// ---------------------------------------------------------------- fichiers
enum class TiffCompression : uint8_t { None, Lzw, Deflate, PackBits, Jpeg };
enum class TiffByteOrder : uint8_t { Automatic, Intel, Macintosh };
struct TiffLayout {
    bool planar = false;
    TiffByteOrder byteOrder = TiffByteOrder::Automatic;
    int jpegQuality = 8; // 0 à 12, pour l'image fusionnée uniquement
    // Le plus grand TIFF ordinaire, dont les positions tiennent sur 32 bits. Un fichier qui pourrait le dépasser devient un BigTIFF (PhotoCraft)
    uint64_t most = 0xfff00000u;
    uint64_t free = 0; // octets libres ; 0 pour les mesurer
    bool bigEndian(bool layers) const { return byteOrder == TiffByteOrder::Automatic ? layers : byteOrder == TiffByteOrder::Macintosh; }
};
bool supportsTiffJpeg(PixelFormat format, int width);
// Rendent faux avec la raison en français. Les flottants de 16 bits s'ouvrent en 32 bits.
bool decodeTiff(const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
bool decodeHdr(const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
bool decodeExr(const std::vector<uint8_t>& file, FlatImage& out, std::string& error);
bool decodeExr(const std::vector<uint8_t>& file, const FlatSink& to, std::string& error); // par bandes
bool isTiff(const std::vector<uint8_t>& file);
bool isHdr(const std::vector<uint8_t>& file);
bool isExr(const std::vector<uint8_t>& file);
// pyramid : « Enregistrer la pyramide d'images » de la boîte Options TIFF (PhotoCraft) : après l'image, des copies à la
// moitié, au quart… de la taille (couleurs et alpha, marquées NewSubfileType 1), jusqu'à 64 pixels sur le grand côté
std::vector<uint8_t> encodeTiff(const FlatImage& image, TiffCompression compression = TiffCompression::None, bool pyramid = false);
// Lu et mis en tuiles par bandes, comme decodeTiff puis documentFromFlat ; budget : octets que les tuiles peuvent prendre (0 : sans
// limite). Si le fichier a une pile de calques et que layers est donné, doc n'a pas de pixels : restoreTiffLayers les donne
struct TiffLayers;
bool openTiff(const FileSource& file, Document& doc, const std::string& background, const std::string& layer, std::vector<std::string>& warnings,
              std::string& error, TiffLayers* layers = nullptr, uint64_t budget = 0);
// Un niveau de la pyramide : la moitié de la taille arrondie au-dessus, chaque bloc de 2 × 2 en moyenne (couleurs
// pondérées par l'alpha), sans les couches alpha (PhotoCraft half_size)
FlatImage halfSize(const FlatImage& image);
// RVB ou gris en 32 bits seulement (voir forFile)
std::vector<uint8_t> encodeHdr(const FlatImage& image);
std::vector<uint8_t> encodeExr(const FlatImage& image);
// Fichier › Ouvrir les parties EXR… (PhotoCraft) : les parties à plat d'un fichier OpenEXR, puis ses groupes de couches
// préfixées (« diffuse.R », « diffuse.G », « diffuse.B », « diffuse.A » font le groupe « diffuse »)
struct ExrEntry {
    enum class Kind : uint8_t { Part, Group } kind = Kind::Part;
    std::string name;        // nom de la partie (« part 0 » sans attribut name), ou préfixe du groupe
    std::string view;        // attribut view d'une partie (fichiers stéréo)
    int width = 0, height = 0; // partie seulement
    int channels = 0;        // couches R, G, B, A ou Y de la partie ; 3 ou 4 pour un groupe
};
bool exrEntries(const std::vector<uint8_t>& file, std::vector<ExrEntry>& out, std::string& error);
struct ExrSelection {
    std::vector<std::string> parts, groups;
    std::string view = "both"; // « both », « left » ou « right »
    bool precomp = false;      // calque « beauty (precomp) » : somme additive des AOV de la passe lumineuse
};
struct NamedFlat {
    std::string name;
    FlatImage image;
};
// Calques en RVBA 32 bits (un gris remplit R, V et B), dans l'ordre : parties, groupes, puis le precomp au-dessus
bool importExrParts(const std::vector<uint8_t>& file, const ExrSelection& selection, std::vector<NamedFlat>& out, std::vector<std::string>& warnings, std::string& error);

// PNG gris avec transparence, 8 ou 16 bits : le seul que Qt ne sait pas écrire (il en ferait du RVB)
std::vector<uint8_t> encodeGrayAlphaPng(const FlatImage& image);
bool encodeGrayAlphaPng(const FlatBands& image, const FileSink& sink); // les mêmes octets, au fur et à mesure
// Les blocs IDAT d'un PNG non entrelacé, sans jamais tenir l'image entière : fill(y, n, out) donne n rangées à partir de y, de row octets
// chacune, dans l'ordre du PNG. Chaque groupe de rangées se filtre et se compresse sur son cœur
struct PngRows {
    int height = 0;
    size_t row = 0;
    size_t unit = 1;    // octets par pixel
    bool filter = true; // faux pour des couleurs indexées
    std::function<bool(int y, int n, uint8_t* out)> fill;
};
void setPngHeight(std::span<uint8_t> png, int height); // dans le bloc IHDR
bool writePngRows(SinkWriter& out, const PngRows& rows); // faux si fill ou le puits a refusé

// ---------------------------------------------------------------- document
// Un seul calque : Arrière-plan si l'image est opaque, sinon « Calque 0 » (noms donnés par l'appelant)
Document documentFromFlat(const FlatImage& image, const std::string& background, const std::string& layer);
// Le même document, l'image étant donnée par bandes, de haut en bas. across : la rangée y de l'image est la colonne y du
// document (head décrit l'image)
class FlatReader {
public:
    // pixels faux : seules les couches alpha sont gardées, le calque reste vide
    explicit FlatReader(const FlatImage& head, bool pixels = true, bool across = false);
    void add(const FlatImage& band);
    Document finish(const std::string& background, const std::string& layer);

private:
    void place(const FlatImage& from, int y, int n); // une rangée de tuiles
    Document doc_;
    FlatImage held_; // rangées en attente d'une rangée de tuiles entière
    int rows_ = 0, waiting_ = 0;
    bool opaque_ = true, pixels_, across_;
    PlainTiles plain_;
};

// Un calque par image, dans l'ordre (le premier en bas), en haut à gauche ; la zone de travail est la plus grande
// des images, le format et le profil ceux de la première
Document documentFromLayers(const std::vector<NamedFlat>& layers);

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
    std::optional<Rgba8> clear;          // transparence gardée : couleur donnée aux pixels tout à fait transparents
    Rgba8 matte{255, 255, 255, 255}; // fond sous la transparence, alpha nul pour garder les couleurs droites
};
// L'image prête à écrire (PhotoCraft prepare_flat) : un document sans profil est étiqueté, un mode que le format ne sait
// pas garder passe en sRVB, la transparence non gardée est posée sur du blanc, un format sans profil reçoit du sRVB
FlatImage forFile(const Document& doc, FileTraits traits);
FlatBands fileBands(const Document& doc, FileTraits traits); // la même par bandes ; le document doit vivre autant
bool documentOpaque(const Document& doc); // l'image fusionnée n'a aucun pixel transparent
// Étapes, employées aussi par les exports
bool convertFlatToSrgb(FlatImage& image); // en sRVB 8 ou 16 bits (gris : sGray) ; faux : déjà là
void matteOverWhite(FlatImage& image);
void toSample(FlatImage& image, SampleType s); // profondeur seule (32 bits : lumière linéaire, voir linearLight)

// ---------------------------------------------------------------- options d'enregistrement (PhotoCraft)
// Options JPEG : la qualité de Photoshop (0 à 12 : Faible 0 à 4, Moyenne 5 à 7, Élevée 8 et 9, Maximum 10 à 12) en
// qualité d'encodeur (1 à 100), round(q / 12 × 99 + 1), et la qualité de l'échelle la plus proche d'une qualité d'encodeur
int jpegQualityPercent(int quality);
int jpegQualityStep(int percent);
int jpegQualityPreset(int quality); // la qualité du préréglage où tombe quality : 3, 5, 8 ou 10
// La qualité (1 à 100, échelle de l'IJG) à laquelle un JPEG a le plus probablement été enregistré, d'après ses tables
// de quantification (craft jpeg_quality) ; 0 sans table de luminance utilisable ou hors JPEG
int jpegFileQuality(std::span<const uint8_t> file);
// La compression de la première image d'un WebP : 100 sans perte, sinon sa qualité probable de 1 à 99 ; -1 hors WebP
int webpFileQuality(std::span<const uint8_t> file);
// Options Targa : la résolution proposée d'abord, 32 bits avec une couche alpha (hors tons directs), sinon 24
// (PhotoCraft tga_default_bits)
int tgaDefaultBits(const Document& doc);

} // namespace img

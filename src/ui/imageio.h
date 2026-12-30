// Lecture et écriture des images à plat sans perdre le mode, la profondeur ni le profil. PNG, JPEG, BMP… passent par
// Qt, sauf la lecture des grands JPEG séquentiels et l’écriture JPEG (jpegreader.h et jpegwriter.h).
// TIFF, OpenEXR et Radiance HDR passent par core/imagefile.h (Qt ne les lit pas, ou dépend d'un module absent). Targa,
// DDS, QOI, FITS, DICOM, DPX, Cineon, Amiga IFF, PCX et Netpbm par core/rastercodecs.h.
#pragma once

#include "core/imagefile.h"
#include "core/nativepixels.h"
#include "core/pdfx.h"
#include "core/quantize.h"
#include "core/rastercodecs.h"

#include <mutex>
#include <vector>
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QStringList>

#include <atomic>
#include <functional>
#include <optional>

namespace imageio {

QStringList readableSuffixes(); // extensions de Qt et des lecteurs intégrés à Imagine, en minuscules
QStringList writableSuffixes();

// Lit une image ; format vide : d'après le contenu. shown (facultatif) reçoit l'image de Qt, pour ses textes : ses pixels peuvent manquer.
// warnings : ce que la lecture a laissé de côté. asStored : un JPEG, un PNG ou un WebP fixe garde l'orientation de ses
// pixels (Préférences › Ignorer les métadonnées de rotation) ; les autres formats sont toujours redressés (PhotoCraft)
bool read(const QString& path, const QByteArray& format, img::Document& doc, QString& error, QImage* shown = nullptr, QStringList* warnings = nullptr, bool asStored = false, bool svgPage = false);
// svgPage : un SVG dont la page est en pouces, cm, mm, points ou picas s'ouvre à cette taille, à 72 pixels par pouce ; importé dans
// un document, il garde un pixel par unité (PhotoCraft #31734)
bool svgLosesImage(const QByteArray& bytes); // une de ses images ne se lit pas : Qt dessine le reste sans rien dire
QSize svgPageSize(const QByteArray& bytes, QSize drawn); // vide : la page est en pixels
// Pourquoi Qt ne doit pas lire ces octets : un SVG piégé, compressé ou mis dans une image d'un autre, qui le bloquerait. Vide pour tout
// autre SVG et pour une image. À demander avant toute lecture d'octets venus d'ailleurs
QString svgTrap(const QByteArray& bytes);
// Ce qui passe la garde peut encore peindre des heures : le masque d'une page de 40 pixels peut en avoir des millions, et Qt ne
// s'arrête pas. work se fait donc dans un fil à lui, que l'on laisse finir seul après Annuler (l'arrêt d'un calcul en lève
// Cancelled, sinon une boîte le propose) ou svgSeconds : il ne touche que ce qu'il possède. Faux : error dit pourquoi
bool svgAside(std::function<void()> work, QString& error, int seconds = 0);
inline std::atomic<int> svgSeconds{300};
int svgLeft(); // dessins laissés, pas encore finis
void leaveSvg(int code); // en sortant du programme : s'il en reste, le quitte sans attendre
// Un SVG lu et dessiné ainsi ; scaled : la taille voulue d'après la sienne. Nulle : error dit pourquoi
QImage svgImage(const QByteArray& bytes, QString& error, const std::function<QSize(QSize)>& scaled = {}, const QByteArray& format = {}, int seconds = 0);
QByteArray plainSvg(const QByteArray& bytes, bool* whole = nullptr); // un .svgz décompressé ; whole faux : il est trop long, le début

// Un SVG peut montrer une image du disque par son chemin, et Qt la lit. Pendant un pilotage externe (src/remote), aucun fichier
// hors des dossiers accordés : un tel SVG est refusé, aussi dans un autre document (un objet dynamique, un calque)
class OwnFilesOnly {
public:
    OwnFilesOnly();
    ~OwnFilesOnly();
    Q_DISABLE_COPY(OwnFilesOnly)
};
bool ownFilesOnly(); // pendant ce temps : personne n'est devant la fenêtre pour répondre
bool svgRefused(const QByteArray& bytes); // vrai seulement pendant ce temps, pour un SVG qui sort de lui-même

// Le même dessin sans ce qu'il désigne hors de lui : feuille de style, image montrée par son chemin, ou SVG mis dans une image. lost : une
// image est partie. Vide : illisible ou compressé
QByteArray ownSvg(const QByteArray& bytes, bool* lost = nullptr);

// Options JPEG : Options de format (PhotoCraft JpegFormat)
enum class JpegFormat { Baseline, Optimized, Progressive }; // Standard de la ligne de base, Ligne de base optimisée, Progressif
struct WriteOptions {
    int quality = 92; // JPEG, AVIF et WebP
    bool qualityAsked = false; // une étape d'action donne quality : un WebP la suit au lieu de garder celle de son fichier
    JpegFormat jpegFormat = JpegFormat::Baseline;
    img::TiffCompression tiff = img::TiffCompression::None;
    std::optional<bool> tiffTransparency; // Enregistrer la transparence ; faux : posée sur du blanc, vide : gardée
    bool tiffLayers = true, tiffLayerZip = false;
    bool tiffPyramid = false;             // Enregistrer la pyramide d'images
    img::RasterWriteOptions raster;       // Options Targa et Options DDS
    QString comment;  // copyright, en commentaire dans un JPEG
    QByteArray exif;  // WebP : le bloc EXIF de la photo, déjà prêt ; un JPEG le reçoit après coup, sans y mettre sa résolution
    bool embed = true; // Inclure le profil ICC
    img::TiffLayout tiffLayout;
    img::Rgba8 jpegMatte{255, 255, 255, 255};
    std::optional<img::Rgba8> pngMatte; // le PNG s'écrit sans transparence, posé sur cette couleur ; vide : transparence gardée
    std::optional<img::Rgba8> pngClear; // couleur des pixels tout à fait transparents d'un PNG ; vide : la leur
    int jpegScans = 3;   // balayages du mode progressif, de 3 à 5
    std::optional<bool> jpegFullChroma; // chrominance 4:4:4 ou 4:2:0 imposée ; vide : d'après le cran de qualité
    bool jpegRestarts = true;           // repères de reprise à chaque rangée, comme Enregistrer sous de Photoshop
    // Première rangée des tables de quantification (luminance, chrominance) à la place de celles de quality ; les autres en suivent
    std::optional<std::array<std::array<uint8_t, 8>, 2>> jpegRows;
    int jp2Quality = 100; // JPEG 2000 : 100 sans perte, 1 à 99 avec perte
    int jxlQuality = 100; // JPEG XL : 100 sans perte, 1 à 99 avec perte
    // Enregistrer une copie › Calques et Couches alpha (PhotoCraft layers et alphaChannels, #19865) ; l'étape les garde à part
    bool copyLayers = true, copyAlpha = true;
    bool inPlace = false; // Fichier › Enregistrer : un PSD garde son choix d'image fusionnée
    std::optional<img::PdfXOptions> pdfX; // PDF : la norme demandée par l'imprimeur ; vide : un PDF ordinaire
};
bool tiffCanKeepLayers(const img::Document& doc);
// Le fichier d'une image aplatie ; vide en cas d'échec, avec sa raison. notes : ce que le format n'a pas gardé
QByteArray write(const img::Document& doc, const QString& suffix, const WriteOptions& options, QString& error, QStringList* notes = nullptr);

// Le même, écrit au fur et à mesure pour un TIFF, un PNG ou un JPEG ; faux en cas d'échec, error vide si le puits a refusé
bool writeTo(const img::FileSink& sink, const img::Document& doc, const QString& suffix, const WriteOptions& options, QString& error, QStringList* notes = nullptr);

// Un document RVB 8 bits, ses rangées données de haut en bas par bandes de kTile
class ImageRows {
public:
    ImageRows(int width, int height) : doc_(width, height) { doc_.addLayer({}); }
    void add(const QImage& rows, int y);
    // Comme dans Photoshop : une image opaque s'ouvre en calque Arrière-plan, une image transparente en « Calque 0 »
    img::Document finish(const std::string& background, const std::string& layer);

private:
    img::Document doc_;
    img::PlainTiles plain_;
    bool opaque_ = true;
};

// Une image déjà rendue (plan de travail, composition, calque), aux nombres du profil donné (nullptr : sRVB)
QByteArray writeImage(const QImage& image, const img::IccProfilePtr& profile, const QString& suffix, const WriteOptions& options, QString& error);
// Un JPEG depuis une image en gris ou RVB 8 bits, avec ce profil (nullptr : aucun) et cette résolution ; vide en cas d'échec
QByteArray jpegImage(const QImage& image, const img::IccProfilePtr& profile, double dpi, const WriteOptions& options);

// Entrée des réducteurs de palette du cœur, RVBA droits entre 0 et 1.
std::vector<img::RgbaF> rgbaFloats(const QImage& image);

// Exports 8 bits : profil des nombres que rend Document::composite (nullptr : sRVB), et passage en sRVB
img::IccProfilePtr shownProfile(const img::Document& doc);
void convertToSrgb(QImage& image, const img::IccProfilePtr& profile);
// Le profil d'un OpenEXR qui n'en dit aucun : sRVB linéaire, ou ACEScg d'après les Préférences (PhotoCraft #4908)
img::IccProfilePtr exrProfile();
// Pose un profil sur l'image : Qt l'écrit alors dans le fichier
void tag(QImage& image, const img::IccProfilePtr& profile);

// Vignette fusionnée par bandes, dans les couleurs du document ou en sRVB pour le fichier.
constexpr int kPreviewSide = 256;
QImage thumbnail(const img::Document& doc, int maxSide);
// La même, de rangées RVBA prémultipliées 8 bits données dans n'importe quel ordre, de plusieurs fils à la fois
class ThumbnailSum {
public:
    ThumbnailSum(int width, int height, int maxSide);
    void add(const uint8_t* px, int y, int rows); // rangées entières
    bool whole() const { return rows_ == h_; }
    QImage image() const;

private:
    int w_, h_, tw_ = 0, th_ = 0, rows_ = 0;
    double scale_ = 1;
    std::vector<double> acc_;
    std::vector<int> count_;
    std::mutex lock_;
};
QImage filePreview(const img::Document& doc, int maxSide = kPreviewSide);

} // namespace imageio

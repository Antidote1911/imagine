// Fichier › Exportation › Enregistrer pour le web (hérité) : réglages, paramètres prédéfinis et calculs de PhotoCraft
// (crates/engine-core/src/cmd/web_cmds : settings.rs, optimizer.rs, save_web.rs). Réduction des couleurs du GIF et du
// PNG-8 (palette, accrochage Web, tramage par table inverse de 6 bits par couche), écriture du PNG (entrelacé ou non,
// indexé ou en couleurs vraies), du WBMP, et page HTML des tranches. JPEG et WebP sont écrits par Qt (interface).
#pragma once

#include "nativepixels.h"
#include "quantize.h"
#include "types.h"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace img::web {

enum class Format : uint8_t { Gif, Png8, Png24, Jpeg, Webp, Wbmp };
// Table des couleurs de la boîte (Restrictive : les 216 couleurs Web)
enum class Table : uint8_t { Perceptual, Selective, Adaptive, Restrictive, Exact, BlackWhite, Grayscale };
enum class Metadata : uint8_t { None, Copyright, CopyrightAndContact, All };

struct Settings {
    Format format = Format::Png24;
    Table table = Table::Selective;
    int colors = 256; // 2 à 256
    DitherKind dither = DitherKind::Diffusion;
    int ditherAmount = 88; // %
    bool transparency = true;
    DitherKind transparencyDither = DitherKind::None; // tramage de la transparence (GIF, PNG-8)
    int transparencyAmount = 100;                      // % (tramage par diffusion)
    std::optional<Rgb8> matte = Rgb8{255, 255, 255};  // cache ; vide : aucun
    bool interlaced = false;
    int webSnap = 0;  // %
    int lossy = 0;    // GIF, de 0 à 100 : écart de couleur accepté pour prolonger une suite de pixels (PhotoCraft #26483)
    int quality = 60; // JPEG, WebP avec perte
    bool lossless = false, progressive = false, optimized = true, embedIcc = false;
    Metadata metadata = Metadata::Copyright;
    bool convertToSrgb = true;
    bool operator==(const Settings&) const = default;
};

// Paramètres prédéfinis de la boîte, dans l'ordre de PhotoCraft (GIF 128 avec simulation… PNG-8 128 avec simulation)
const std::vector<std::string>& presetNames();
std::optional<Settings> preset(const std::string& name);

bool indexed(Format f);
const char* extension(Format f); // gif, png, jpg, webp, wbmp

// Image réduite (GIF, PNG-8) : palette écrite (couleurs retouchées comprises, puis l'entrée transparente), indices, table
// d'origine (opaque) et entrée transparente (−1 : aucune)
struct Indexed {
    std::vector<Rgb8> palette;
    std::vector<Rgb8> table;
    std::vector<uint8_t> indices;
    int transparent = -1;
};
// px : RVBA droits de 0 à 1, w de large. table : palette imposée (vide : calculée). edits : couleurs remplacées après la
// réduction (index de la table, nouvelle couleur). Vide, avec error, si la palette ne peut pas être faite.
Indexed reduce(std::vector<RgbaF> px, int w, const Settings& s, const std::vector<Rgb8>& table = {},
               const std::vector<std::pair<int, Rgb8>>& edits = {}, std::string* error = nullptr);
// Document en Couleurs indexées : sa table entière, dans l'ordre, et l'entrée de chaque pixel (règle d'export_mode_specific de
// PhotoCraft, io/flat.rs) : l'entrée notée tant qu'elle a sa couleur, sinon la plus proche ; l'entrée transparente ne sert qu'aux
// pixels transparents. px : RVBA droits de 8 bits, image posée à (x0, y0) du document. Le blanc mis sous la transparence et les
// pixels vides prennent une entrée de plus quand la table n'en a pas. Vide : pas de table, ou plus de place pour cette entrée.
std::optional<Indexed> keepEntries(const uint8_t* px, int w, int h, size_t stride, const DocumentColor& color, int x0, int y0);

// WBMP (format 0) : blanc là où white est vrai ; et le passage au noir et blanc de PhotoCraft (gris 0,299/0,587/0,114 sur
// le cache, seuil, motif ou diffusion selon le tramage)
std::vector<uint8_t> encodeWbmp(int w, int h, const std::vector<bool>& white);
std::vector<bool> toWbmp(const std::vector<RgbaF>& px, int w, const Settings& s);

// PNG 8 bits : RVB (3) ou RVBA (4) entrelacés, ou indexé (palette et transparent, −1 : aucun) ; interlaced : Adam7.
// icc : profil iCCP (vide : aucun) ; dpi (0 : rien) ; xmp : paquet XMP (iTXt), vide : aucun
struct PngExtras {
    std::vector<uint8_t> icc;
    double dpi = 0;
    std::string xmp;
    std::vector<uint8_t> exif;
};
std::vector<uint8_t> encodePng(int w, int h, int channels, const std::vector<uint8_t>& data, bool interlaced, const PngExtras& extras = {});
std::vector<uint8_t> encodeIndexedPng(int w, int h, const std::vector<uint8_t>& indices, const std::vector<Rgb8>& palette, int transparent,
                                      bool interlaced, const PngExtras& extras = {});

// Page HTML des tranches (Enregistrer : HTML et images) : un tableau d'une colonne par bord x et d'une ligne par bord y,
// colspan et rowspan par tranche, et une rangée d'espacement qui fixe les largeurs (spacer : chemin de l'image, vide : aucune)
struct HtmlCell {
    Rect rect;
    std::string attributes; // « bgcolor=… » d'une tranche Aucune image
    std::string body;
};
// Fin des lignes de la page, celle du système où elle est écrite (PhotoCraft #28226)
#ifdef _WIN32
inline constexpr const char* kPageEol = "\r\n";
#else
inline constexpr const char* kPageEol = "\n";
#endif
// Du balisage écrit avec « \n », en lignes de la page. Pas pour le texte d'une tranche, qui reste tel quel
std::string pageLines(const std::string& markup, const std::string& eol = kPageEol);
std::string htmlTable(const std::string& title, int w, int h, const std::vector<HtmlCell>& cells, const std::string& spacer, const std::string& eol = kPageEol);
// Un tableau d'images aux rectangles donnés a-t-il besoin d'images d'espacement ? Oui si une colonne n'a pas d'image de sa seule
// largeur, ou une rangée de sa seule hauteur (PhotoCraft #28224)
bool needsSpacer(const std::vector<Rect>& rects);
std::string htmlEscape(const std::string& s);
// Lien d'une tranche accepté dans la page : relatif, http(s), ftp(s), mailto, tel
bool safeSliceUrl(const std::string& url);
// Nom de fichier tiré d'un nom de tranche : lettres, chiffres, « - » et « _ » ; le reste devient « _ »
std::string sliceFileName(const std::string& name);

// Fichier › Automatisation › Modules externes Generator › Fichiers d'image (règles de PhotoCraft, Generator de Photoshop) : un calque nommé « logo.png »,
// « 200% logo@2x.png », « 48x48 icones/a.png8 », « photo.jpg80% » (plusieurs séparés par « , » ou « + ») demande ces
// fichiers ; un calque « default … » donne des variantes (taille, dossier « bas/ », suffixe « @2x ») à tous
struct AssetSpec {
    std::string file;   // chemin relatif, extension comprise
    std::string format; // png8, png24, png32, jpg, gif, webp
    std::optional<int> quality;                     // JPEG : 1 à 100
    std::optional<double> scale, width, height;     // échelle (1 = 100 %), taille en pixels (vide : proportions)
    bool operator==(const AssetSpec&) const = default;
};
struct AssetDefault {
    std::optional<double> scale, width, height;
    std::string folder, suffix;
    bool operator==(const AssetDefault&) const = default;
};
// why : ce qui est impossible dans le nom (qualité hors de 1 à 10, échelle de 0 %), qui ne fait pas de fichier
std::vector<AssetSpec> parseAssetName(const std::string& name, double dpi, std::vector<std::string>* why = nullptr);
std::optional<std::vector<AssetDefault>> parseAssetDefaults(const std::string& name, double dpi);
// Les réglages d'écriture d'un fichier demandé
Settings assetSettings(const AssetSpec& spec);
// Un chemin relatif sans élément dangereux (vide, « . », « .. », fin en point ou espace, « : », nom de périphérique de
// Windows) ; parts reçoit ses éléments
bool assetPathSafe(const std::string& relative, std::vector<std::string>* parts = nullptr);

} // namespace img::web

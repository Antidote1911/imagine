// Fichiers Photoshop (PSD et PSB) : lecture et écriture d'un document entier, d'après PhotoCraft (crates/psd et
// crates/io). psdfile : les sections du fichier ; psdimport et psdexport : la correspondance avec Document ; psdstyle,
// psdadjust, psdvector, psdtext, psdsmart, psdextra : celle de chaque sorte de bloc.
#pragma once

#include "../document.h"
#include "../exif.h"
#include "psdsource.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace img {

struct PsdReadOptions {
    // Mémoire que les pixels peuvent prendre, calculée avant d'en décoder un seul (PhotoCraft : 2 Gio)
    uint64_t pixelBudget = uint64_t{2} << 30;
    // Contenu d'un objet dynamique qui n'est pas un PSD (JPEG, PNG, PDF…) : lu par l'interface ; rien s'il ne se lit pas
    std::function<std::optional<Document>(const std::string& name, const std::vector<uint8_t>& bytes)> openContents;
    int depth = 0; // objets dynamiques emboîtés
    bool keepMerged = true; // garder l'image fusionnée du fichier, pour l'écrire telle quelle si rien n'a changé
    std::function<bool()> unchanged; // demandé après lecture : faux si le fichier a changé entre-temps
};

struct PsdWriteOptions {
    bool big = false; // PSB ; pris d'office au-delà de 30 000 pixels ou de 2 Go
    bool maximizeCompatibility = true; // image fusionnée véritable, sinon une image blanche
    bool mergedOnWhite = true; // l'image fusionnée transparente est posée sur du blanc, comme dans Photoshop
    bool layers = true;
    bool alphaChannels = true;
    bool spotChannels = true;
    bool embedProfile = true;
    struct Thumbnail { // vignette JPEG, pour les explorateurs de fichiers ; faite par l'interface
        std::vector<uint8_t> jpeg;
        int width = 0, height = 0;
    } thumbnail;
    // La vignette faite au passage : begin puis add reçoivent les rangées RVBA prémultipliées de l'image fusionnée si l'écriture
    // la compose en 8 bits RVB, dans n'importe quel ordre et de plusieurs fils ; finish la rend, qu'il ait tout reçu ou non
    struct {
        std::function<void()> begin;
        std::function<void(const uint8_t* px, int y, int rows)> add;
        std::function<Thumbnail()> finish;
    } later;
    std::string xmp; // Fichier › Informations ; vide : celui du fichier d'origine
    int depth = 0;
    bool* merged = nullptr; // rend vrai si le fichier écrit a la vraie image fusionnée : un document aplati l'a toujours
    uint64_t* reopening = nullptr; // rend le PsdReadOptions::pixelBudget qu'il faudra pour rouvrir le fichier écrit
};

// Les premiers octets sont-ils ceux d'un PSD ou d'un PSB ?
bool isPsd(std::span<const uint8_t> data);
// Accueil, en l'absence de vignette JPEG. Vérifier les 26 premiers octets avant de lire le fichier,
// puis décoder uniquement l'image fusionnée, sans ouvrir les calques ni les objets incorporés.
bool psdPreviewFits(std::span<const uint8_t> header, uint64_t fileSize);
std::optional<Document> readPsdPreview(std::span<const uint8_t> data);
// Faux et error rempli si rien n'est lisible. warnings : ce qui n'a pas été repris tel quel (textes pour l'utilisateur).
bool readPsd(std::span<const uint8_t> data, Document& doc, std::string& error, std::vector<std::string>* warnings = nullptr,
             const PsdReadOptions& options = {});
// De même, sans garder le fichier en mémoire : les pixels sont lus et décodés par bandes
bool readPsdFile(const PsdSource& source, Document& doc, std::string& error, std::vector<std::string>* warnings = nullptr,
             const PsdReadOptions& options = {});
// Vide et error rempli en cas d'échec.
std::vector<uint8_t> writePsd(const Document& doc, std::string& error, std::vector<std::string>* warnings = nullptr,
                              const PsdWriteOptions& options = {});
// De même, au fur et à mesure. Faux en cas d'échec ; error reste vide si c'est sink qui a refusé
bool writePsd(const Document& doc, const PsdSink& sink, std::string& error, std::vector<std::string>* warnings = nullptr,
              const PsdWriteOptions& options = {});
// Les repères des ressources Photoshop d'un JPEG (segments APP13) ou d'un TIFF (PhotoCraft #7300)
std::vector<Guide> resourceGuides(std::span<const uint8_t> resources);
// L'échelle de mesure de ces ressources, celle par défaut sans bloc lisible ; et le bloc qui la porte
MeasurementScale resourceScale(std::span<const uint8_t> resources);
std::vector<uint8_t> scaleResource(const MeasurementScale& scale);
// La densité de leur bloc ResolutionInfo (1005)
Density resourceDensity(std::span<const uint8_t> resources);
// Le document porte-t-il des objets dynamiques emboîtés au-delà de ce qu'un PSD convertit (8 niveaux) ? Le contenu
// des plus profonds y est écrit comme des pixels (PhotoCraft NESTED_CONTENTS, #22746). Un fichier lié garde le sien.
bool psdFlattensNested(const Document& doc);
// Un calque vidéo n'a que son image affichée dans un PSD, un PSB ou un TIFF à calques (PhotoCraft #30080). contentsHoldVideo :
// de même dans les contenus de ses objets dynamiques incorporés, que ces fichiers convertissent
bool holdsVideo(const Document& doc);
bool contentsHoldVideo(const Document& doc);
// Paquet XMP du fichier d'où vient le document ; vide sinon
std::string psdXmp(const Document& doc);
std::span<const uint8_t> psdExif(const Document& doc); // la ressource 1058, tant que doc garde son fichier
// Ses données GPS : bloc EXIF (ressource 1058), puis paquet XMP
GpsRows psdGps(const Document& doc);
// Et celles de l'appareil photo
CameraRows psdCamera(const Document& doc);
// Supprimer le dernier effet d'un calque abandonne aussi les effets d'origine qu'Imagine n'a pas su lire (PhotoCraft)
void dropPsdStyle(Layer& layer);
// Famille et style d'une police dont un fichier ne donne que le nom PostScript (« MyriadPro-BoldIt » : Myriad Pro, Bold Italic)
std::pair<std::string, std::string> fontOfPostScript(const std::string& name);
// L'inverse, pour les textes écrits : celui de la police installée, donné par l'interface ; vide s'il n'est pas connu. Appelé d'un fil quelconque
void setPostScriptNames(std::function<std::string(const std::string& family, const std::string& style)> names);

} // namespace img

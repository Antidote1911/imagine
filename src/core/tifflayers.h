// Un TIFF à calques reste une image à plat lisible sans Photoshop. Les deux étiquettes
// de la première page portent les ressources (34377) et la pile de calques (37724).
#pragma once
#include "imagefile.h"
#include "psd/psd.h"

#include <functional>
#include <optional>

namespace img
{
struct TiffLayers {
    std::vector<uint8_t> resources, layers;
    // Pile laissée dans le fichier lu (openTiff) : elle n'est chargée que si l'ordre des octets doit changer
    const FileSource* file = nullptr;
    uint64_t at = 0, size = 0;
    // Pile écrite au fur et à mesure (tiffLayerData, stream), une seule fois : rend le nombre d'octets, rien en cas d'échec
    std::function<std::optional<uint64_t>(const FileSink&)> write;
    // Refait la pile, celle-ci étant déjà partie : dans la forme des PSB, dont les longueurs tiennent sur 64 bits, pour un BigTIFF
    // (tiffLayerData ; le document doit vivre autant)
    std::function<bool(TiffLayers&)> again;
    bool big = false; // déjà dans cette forme
    bool empty() const { return layers.empty() && !size && !write; }
};
// page : une position donnée par tiffPages ; 0 : la première image en pleine résolution
bool decodeTiff(const std::vector<uint8_t>& file, FlatImage& out, std::string& error, TiffLayers* layers, uint64_t page = 0);
// Les pages d'un TIFF, dans l'ordre : sa suite principale sans les vignettes, copies réduites ni masques. complete : faux si
// la suite est abîmée, tourne en rond ou dépasse 10 000 répertoires
std::vector<uint64_t> tiffPages(const std::vector<uint8_t>& file, bool& complete);
std::vector<uint8_t> encodeTiff(const FlatImage& image, TiffCompression compression, bool pyramid, TiffLayers* layers, TiffLayout layout = {}, std::string* error = nullptr);
// Les mêmes octets, au fur et à mesure. Au-delà de layout.most, un BigTIFF, recommencé au début du puits si la
// taille n'était pas prévisible. Faux si le puits a refusé (error reste vide)
bool encodeTiff(const FlatBands& image, const FileSink& sink, TiffCompression compression, bool pyramid, TiffLayers* layers, TiffLayout layout = {}, std::string* error = nullptr);
// stream : la pile reste à écrire (TiffLayers::write), dans l'ordre Macintosh ; le document doit vivre autant. big : la forme des PSB,
// que prend d'elle-même une pile de plus de 4 Go
bool tiffLayerData(const Document& doc, bool zip, bool alpha, bool embed, TiffLayers& out, std::string& error, std::vector<std::string>& warnings, const std::string& xmp = {}, bool stream = false,
                   bool big = false);
// Convertit en place une copie de travail. En cas d'échec, abandonner cette copie.
bool setTiffLayerByteOrder(TiffLayers& layers, bool bigEndian);
bool restoreTiffLayers(const TiffLayers& layers, Document& flat, std::vector<std::string>& warnings, PsdReadOptions options = {});
} // namespace img

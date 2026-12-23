// Un TIFF à calques reste une image à plat lisible sans Photoshop. Les deux étiquettes
// de la première page portent les ressources (34377) et la pile de calques (37724).
#pragma once
#include "imagefile.h"
#include "psd/psd.h"

namespace img
{
struct TiffLayers {
    std::vector<uint8_t> resources, layers;
};
// page : une position donnée par tiffPages ; 0 : la première image en pleine résolution
bool decodeTiff(const std::vector<uint8_t>& file, FlatImage& out, std::string& error, TiffLayers* layers, uint64_t page = 0);
// Les pages d'un TIFF, dans l'ordre : sa suite principale sans les vignettes, copies réduites ni masques. complete : faux si
// la suite est abîmée, tourne en rond ou dépasse 10 000 répertoires
std::vector<uint64_t> tiffPages(const std::vector<uint8_t>& file, bool& complete);
std::vector<uint8_t> encodeTiff(const FlatImage& image, TiffCompression compression, bool pyramid, TiffLayers* layers, TiffLayout layout = {}, std::string* error = nullptr);
bool tiffLayerData(const Document& doc, bool zip, bool alpha, bool embed, TiffLayers& out, std::string& error, std::vector<std::string>& warnings, const std::string& xmp = {});
// Convertit en place une copie de travail. En cas d'échec, abandonner cette copie.
bool setTiffLayerByteOrder(TiffLayers& layers, bool bigEndian);
bool restoreTiffLayers(const TiffLayers& layers, Document& flat, std::vector<std::string>& warnings, PsdReadOptions options = {});
} // namespace img

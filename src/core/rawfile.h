// Développement de fichiers de capteur. Le fichier d’origine est toujours ouvert en lecture seule.
#pragma once
#include "imagefile.h"
#include "cameraraw.h"
#include "exif.h"
#include <string_view>

namespace img
{
enum class RawDemosaic { Ahd, Mhc, Bilinear };
// Cadre dans l’image du capteur après orientation. Angle du cadre dans le sens horaire.
struct RawCrop {
    double left = 0, top = 0, right = 1, bottom = 1, angle = 0;
    bool operator==(const RawCrop&) const = default;
    bool valid() const;
};
struct RawSource {
    std::shared_ptr<const std::vector<uint8_t>> bytes;
    std::string name;
    RawDemosaic method = RawDemosaic::Ahd;
    CameraRaw settings;
    RawCrop crop;
};
void cropRaw(Document& doc, const RawCrop& crop);
bool rawSuffix(std::string_view suffix);
bool rawSignature(std::span<const uint8_t> bytes);
inline constexpr const char* rawExtensions[] = {"dng", "nef", "nrw", "cr2", "cr3", "crw", "arw", "sr2", "srf", "raf", "rw2", "orf", "pef",
                                                "3fr", "fff", "iiq", "rwl", "srw", "kdc", "dcr", "erf", "mef", "mrw", "mos", "x3f", "raw"};
CameraInfo rawCameraInfo(std::span<const uint8_t> bytes);
bool decodeRaw(std::span<const uint8_t> bytes, FlatImage& out, RawDemosaic method, std::string& error, CameraInfo* info = nullptr);
} // namespace img

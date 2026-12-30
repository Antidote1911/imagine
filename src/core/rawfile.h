// Développement de fichiers de capteur. Le fichier d’origine est toujours ouvert en lecture seule.
#pragma once
#include "imagefile.h"
#include "cameraraw.h"
#include "exif.h"
#include <array>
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
    bool cameraLook = false; // développé avec le rendu de l'appareil photo (cameralook.h)
};
void cropRaw(Document& doc, const RawCrop& crop);
bool rawSuffix(std::string_view suffix);
bool rawSignature(std::span<const uint8_t> bytes);
inline constexpr const char* rawExtensions[] = {"dng", "nef", "nrw", "cr2", "cr3", "crw", "arw", "sr2", "srf", "raf", "rw2", "orf", "pef",
                                                "3fr", "fff", "iiq", "rwl", "srw", "kdc", "dcr", "erf", "mef", "mrw", "mos", "x3f", "raw"};
CameraInfo rawCameraInfo(std::span<const uint8_t> bytes);
// cameraLook : vrai demande le rendu calé sur le JPEG de l'appareil ; il redevient faux si la photo ne le permet pas
// curve : la courbe des tons de ce rendu, vide sans lui
// failure : pourquoi les données du capteur n'ont pas été lues
enum class RawFailure { None, Unsupported, Damaged, Other };
bool decodeRaw(std::span<const uint8_t> bytes, FlatImage& out, RawDemosaic method, std::string& error, CameraInfo* info = nullptr, bool* cameraLook = nullptr,
               RawFailure* failure = nullptr, RawCurve* curve = nullptr);
// Le plus grand JPEG (ou JPEG XL d'un DNG) que l'appareil a mis dans le fichier, à l'endroit et avec son profil (rawpreview.cpp)
bool rawPreview(std::span<const uint8_t> bytes, FlatImage& out, bool* jpegXl = nullptr);
bool rawIsDng(std::span<const uint8_t> bytes);
// OpcodeList1 à 3 du capteur d'un DNG, vides sans elles
std::array<std::span<const uint8_t>, 3> dngOpcodeLists(std::span<const uint8_t> bytes);
} // namespace img

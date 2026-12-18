// Dossiers des bibliothèques Photoshop (.grd et .abr), ressource « phry ».
#pragma once

#include "psdio.h"

#include <optional>

namespace img::psd {

struct Descriptor;

constexpr size_t kMaxFolderDepth = 32;  // profondeur des dossiers
constexpr size_t kMaxFolderName = 255;  // caractères d'un nom de dossier
constexpr size_t kMaxFolderBytes = 16u << 20;

// Surcoût compté pour chaque nom de dossier, comme une String de 64 bits dans craft-psd
constexpr size_t kFolderNameOverhead = 24;

size_t utf8Length(const std::string& s);
std::string trim(const std::string& s);
std::string utf8Prefix(const std::string& s, size_t n);
std::optional<std::vector<std::vector<std::string>>> readPhry(View data, size_t presets, size_t retained);
Descriptor hierarchyDescriptor(const std::vector<std::vector<std::string>>& folders);

} // namespace img::psd

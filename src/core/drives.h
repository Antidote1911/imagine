// Les disques fixes de l'ordinateur, que montre Préférences › Disques de travail (PhotoCraft #25980 : crates/raster/src/drives.rs)
#pragma once

#include <cstdint>
#include <filesystem>
#include <string_view>
#include <utility>
#include <vector>

namespace img {

// Le dossier d'Imagine sur un disque coché
inline constexpr const char* kScratchFolder = "Imagine Scratch";

struct Drive {
    std::filesystem::path root; // « C:\ », ou le point de montage
    uint64_t free = 0;          // octets que l'utilisateur peut encore écrire
    bool startup = false;       // celui du système
    // Son fichier d'échange va dans le dossier temporaire du système, pas dans kScratchFolder : le disque de démarrage, quand ce
    // dossier y est ou que l'utilisateur ne peut pas écrire à sa racine
    bool usesTemp = false;
};

struct DriveSurvey {
    std::vector<Drive> drives; // ceux où l'utilisateur peut écrire, sans ceux qui n'ont pas de place
    // Pour chaque dossier demandé : il nomme un disque entier, ou kScratchFolder dessus, qui n'est pas là
    std::vector<bool> missing;
};

// temp : dossier temporaire du système. Chaque disque est interrogé dans un fil à part, une seconde au plus : un disque qui ne répond
// pas manque seul, et n'est pas interrogé de nouveau tant que son fil attend
DriveSurvey surveyDrives(const std::filesystem::path& temp, const std::vector<std::filesystem::path>& stored);

// Point de montage et périphérique de chaque disque de /proc/self/mountinfo : un système de fichiers entier sur un périphérique,
// une fois chacun ; ni image, ni disque optique, ni réseau, ni mémoire
std::vector<std::pair<std::filesystem::path, std::filesystem::path>> blockMounts(std::string_view mountinfo);

} // namespace img

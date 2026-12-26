// L'historique d'un document tel que son fichier .imagine le garde (fileformat.h) : chaque état est un document entier, dont les
// tuiles sont partagées avec les autres. History::store le fait, History::adopt le reprend.
#pragma once

#include "document.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct StoredState {
    std::string label;
    uint64_t id = 0;
    uint8_t change = 0;                 // History::Change
    std::optional<uint64_t> origin = {}; // l'état d'où la retouche est partie
    std::vector<uint64_t> visibility = {}; // calques dont l'étape a changé l'œil
    uint64_t symmetryLayer = 0;
    Document doc;
};
struct StoredBranch {
    uint64_t id = 0;
    std::string name;
    std::optional<uint64_t> fork = {}, at = {};
    std::vector<StoredState> states = {};
};
struct StoredSnapshot {
    uint64_t id = 0;
    std::string name;
    StoredState state;
};
struct StoredHistory {
    std::vector<StoredState> states; // du plus ancien au bout de la branche courante
    int index = 0;
    std::vector<StoredBranch> branches;
    uint64_t branch = 1;
    std::string branchName;
    std::vector<StoredSnapshot> snapshots;
    std::optional<uint64_t> openSnapshot, sourceState, sourceSnapshot, keptSource;

    bool spilled = false; // des tuiles attendent sur le disque de travail (Tile::away) : adopt s'en charge, rien d'autre ne les lit

    // Les rangs et les identifiants se tiennent : History peut s'en servir tel quel
    bool valid() const;
};

} // namespace img

// Mémoire de l'ordinateur et du programme (PhotoCraft : crates/raster/src/memory.rs)
#pragma once

#include <cstdint>

namespace img {

struct MemorySample {
    uint64_t total = 0;     // mémoire vive ; celle du groupe de processus s'il en permet moins. 0 : inconnue
    uint64_t available = 0; // ce qui peut encore être pris sans échange du système
    uint64_t resident = 0;  // tenue par ce programme
};
MemorySample measureMemory();

// Ce que le programme peut tenir : percent (1 à 95) de la mémoire, moins quand les autres programmes en laissent moins ; 5 % (au
// moins 256 Mio) restent toujours à l'ordinateur. 0 si la mémoire est inconnue
uint64_t memoryCeiling(const MemorySample& m, int percent);

// Le plus que les pixels d'une seule image rééchantillonnée peuvent prendre : 8 Gio, ou toute la mémoire vive quand il y en a plus
uint64_t rasterBudget(const MemorySample& m);

} // namespace img

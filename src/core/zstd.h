// Décompression Zstandard (RFC 8878), bornée, sans dictionnaire : ce que demandent les entrées compressées des
// documents Affinity. Écrite pour Imagine, d'après la RFC, pour ne pas ajouter de dépendance.
#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

namespace img {

// Les trames qui se suivent dans data, en exactement expected octets. Faux si les données sont abîmées, si une trame demande
// une fenêtre de plus de maxWindow octets ou un dictionnaire, ou si le résultat n'a pas la taille annoncée. La somme de
// contrôle facultative d'une trame n'est pas vérifiée : l'appelant a la sienne.
bool zstdDecompress(const uint8_t* data, size_t size, size_t expected, std::vector<uint8_t>& out, uint64_t maxWindow = uint64_t(64) << 20);

} // namespace img

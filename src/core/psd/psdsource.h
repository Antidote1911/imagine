#pragma once

#include <cstdint>
#include <functional>
#include <span>

namespace img {

// Fichier lu par morceaux, sans le garder en mémoire : read remplit out depuis l'octet at, faux en cas d'échec. Plusieurs
// fils peuvent l'appeler à la fois.
struct PsdSource {
    uint64_t size = 0;
    std::function<bool(uint64_t at, std::span<uint8_t> out)> read;
};

// Fichier écrit de même, d'un seul fil : write pose des octets à la fin (at est alors la taille du fichier) ou sur des octets
// déjà écrits, resize raccourcit le fichier. Faux en cas d'échec : l'écriture s'arrête là.
struct PsdSink {
    std::function<bool(uint64_t at, std::span<const uint8_t> bytes)> write;
    std::function<bool(uint64_t size)> resize;
};

} // namespace img

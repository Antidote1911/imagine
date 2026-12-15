// Profils ICC intégrés au programme (resources/icc, mis en tableaux par cmake/embed-icc.cmake).
#pragma once

#include <cstddef>

namespace img {
struct IccData {
    const char* id;
    const unsigned char* data;
    size_t size;
};
extern const IccData kIccData[];
extern const int kIccDataCount;
} // namespace img

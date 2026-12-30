// Ce que les deux écrivains de PDF (pdfwriter.cpp, pdfx.cpp) partagent
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace img::pdfsyntax {

std::string fixed(double v, int decimals); // toujours avec un point
std::string deflate(const uint8_t* data, size_t size, bool tells = false); // tells : dit progress() et s'arrête par cancellationPoint()
std::string utf16Hex(const std::u32string& text);

} // namespace img::pdfsyntax

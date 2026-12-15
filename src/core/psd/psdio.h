#pragma once

#include "../translate.h"

#include <array>
#include <bit>
#include <cstdint>
#include <cstring>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// Octets d'un PSD : gros-boutistes, lus avec un contrôle de bornes à chaque pas.
namespace img::psd {

using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;

// Fichier illisible. Jamais lancée hors de src/core/psd : readPsd et writePsd la rattrapent.
struct PsdError : std::runtime_error {
    using std::runtime_error::runtime_error;
};

class Reader {
public:
    explicit Reader(View data) : data_(data) {}
    size_t pos() const { return pos_; }
    size_t remaining() const { return data_.size() - pos_; }
    bool atEnd() const { return pos_ >= data_.size(); }
    View rest() const { return data_.subspan(pos_); }
    void seek(size_t p)
    {
        if (p > data_.size()) throw PsdError(translate("core", "fin de fichier inattendue"));
        pos_ = p;
    }
    View bytes(uint64_t n)
    {
        if (n > remaining()) throw PsdError(translate("core", "fin de fichier inattendue"));
        const View v = data_.subspan(pos_, static_cast<size_t>(n));
        pos_ += static_cast<size_t>(n);
        return v;
    }
    void skip(uint64_t n) { bytes(n); }
    uint8_t u8() { return bytes(1)[0]; }
    uint16_t u16() { return static_cast<uint16_t>(number(2)); }
    uint32_t u32() { return static_cast<uint32_t>(number(4)); }
    uint64_t u64() { return number(8); }
    int16_t i16() { return static_cast<int16_t>(u16()); }
    int32_t i32() { return static_cast<int32_t>(u32()); }
    double f64() { return std::bit_cast<double>(u64()); }
    float f32() { return std::bit_cast<float>(u32()); }
    // Longueur de section : 64 bits dans un PSB.
    uint64_t length(bool big) { return big ? u64() : u32(); }
    std::string tag()
    {
        const View v = bytes(4);
        return std::string(v.begin(), v.end());
    }
    // Un nombre d'éléments d'au moins « each » octets : refusé s'il dépasse ce qui reste à lire.
    size_t count(uint64_t n, size_t each)
    {
        if (each && n > remaining() / each) throw PsdError(translate("core", "nombre d'éléments impossible"));
        return static_cast<size_t>(n);
    }

private:
    uint64_t number(int n)
    {
        uint64_t v = 0;
        for (const uint8_t b : bytes(static_cast<uint64_t>(n))) v = v << 8 | b;
        return v;
    }
    View data_;
    size_t pos_ = 0;
};

class Writer {
public:
    Bytes out;
    void u8(uint8_t v) { out.push_back(v); }
    void u16(uint16_t v) { number(v, 2); }
    void u32(uint32_t v) { number(v, 4); }
    void u64(uint64_t v) { number(v, 8); }
    void i16(int v) { u16(static_cast<uint16_t>(v)); }
    void i32(int32_t v) { u32(static_cast<uint32_t>(v)); }
    void f64(double v) { u64(std::bit_cast<uint64_t>(v)); }
    void f32(float v) { u32(std::bit_cast<uint32_t>(v)); }
    void length(uint64_t v, bool big)
    {
        if (big) u64(v);
        else if (v > 0xffffffffu) throw PsdError(translate("core", "section trop grande pour un PSD"));
        else u32(static_cast<uint32_t>(v));
    }
    void tag(std::string_view s) { out.insert(out.end(), s.begin(), s.end()); }
    void bytes(View v) { out.insert(out.end(), v.begin(), v.end()); }
    void pad(size_t multiple, size_t from = 0)
    {
        while ((out.size() - from) % multiple) out.push_back(0);
    }
    // Réserve une longueur, remplie par end() une fois le contenu écrit.
    size_t begin(bool big = false)
    {
        length(0, big);
        return out.size();
    }
    void end(size_t start, bool big = false)
    {
        const uint64_t n = out.size() - start;
        if (!big && n > 0xffffffffu) throw PsdError(translate("core", "section trop grande pour un PSD"));
        const int size = big ? 8 : 4;
        for (int i = 0; i < size; ++i) out[start - 1 - static_cast<size_t>(i)] = static_cast<uint8_t>(n >> (8 * i));
    }

private:
    void number(uint64_t v, int n)
    {
        for (int i = n - 1; i >= 0; --i) out.push_back(static_cast<uint8_t>(v >> (8 * i)));
    }
};

// Textes : UTF-16 dans les structures récentes, Mac Roman dans les anciennes.
std::string fromUtf16(const std::vector<uint16_t>& units); // zéros de fin retirés
std::vector<uint16_t> toUtf16(std::string_view utf8);
std::string fromMacRoman(View bytes);
Bytes toMacRoman(std::string_view utf8); // « ? » pour un caractère absent, 255 octets au plus
std::string readUnicode(Reader& r); // compte sur 32 bits, puis les unités
void writeUnicode(Writer& w, std::string_view utf8, bool nul = false);

} // namespace img::psd

// Filtres Filter Factory fabriqués pour les tests : un faux .8bf (en-tête « MZ », du remplissage, puis la ressource
// PARM telle que Filter Factory l'écrit) et un fichier de réglages .afs.
#pragma once

#include <array>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace ffbuild {

struct Spec {
    std::string category = "Essais", title = "Négatif", copyright = "(c) Imagine", author = "Les tests";
    std::array<int, 8> val{10, 20, 30, 40, 50, 60, 70, 80};
    bool popDialog = true;
    std::array<bool, 4> mapUsed{};
    std::array<bool, 8> ctlUsed{};
    std::array<std::string, 4> mapLabel{"Table A", "Table B", "Table C", "Table D"};
    std::array<std::string, 8> ctlLabel{"Force", "Rayon", "C2", "C3", "C4", "C5", "C6", "C7"};
    std::array<std::string, 4> formula{"255-r", "255-g", "255-b", "a"};
    bool mac = false;      // gros-boutiste, chaînes Pascal, Mac OS Roman
    bool premiere = false; // structure de Premiere (formules B, V, R, A)
};

inline void put32(std::vector<uint8_t>& b, size_t at, uint32_t v, bool big)
{
    for (int i = 0; i < 4; ++i) b[at + static_cast<size_t>(i)] = static_cast<uint8_t>(v >> (big ? 24 - 8 * i : 8 * i));
}

// UTF-8 → Windows-1252 ou Mac OS Roman, pour les quelques lettres accentuées des tests
inline std::string legacy(const std::string& s, bool mac)
{
    std::string out;
    for (size_t i = 0; i < s.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(s[i]);
        if (c == 0xC3 && i + 1 < s.size()) {
            const unsigned char d = static_cast<unsigned char>(s[++i]);
            const unsigned cp = 0xC0 | (d & 0x3F);
            if (!mac) out += static_cast<char>(cp);
            else out += static_cast<char>(cp == 0xE9 ? 0x8E : cp == 0xE8 ? 0x8F : cp == 0xE0 ? 0x88 : '?');
        } else {
            out += static_cast<char>(c);
        }
    }
    return out;
}

inline void putText(std::vector<uint8_t>& b, size_t at, size_t size, const std::string& utf8, bool mac)
{
    const std::string s = legacy(utf8, mac);
    if (mac) {
        b[at] = static_cast<uint8_t>(std::min<size_t>(s.size(), size - 1));
        std::memcpy(&b[at + 1], s.data(), b[at]);
    } else {
        std::memcpy(&b[at], s.data(), std::min(s.size(), size - 1));
    }
}

inline std::vector<uint8_t> parm(const Spec& s)
{
    const bool big = s.mac;
    const size_t size = s.premiere ? 0x206C : 0x2068;
    std::vector<uint8_t> b(size, 0);
    put32(b, 0, static_cast<uint32_t>(size), big);
    put32(b, 4, 1, big); // standalone
    const size_t base = s.premiere ? 12 : 8;
    for (size_t i = 0; i < 8; ++i) put32(b, base + 4 * i, static_cast<uint32_t>(s.val[i]), big);
    put32(b, base + 32, s.popDialog, big);
    for (size_t i = 0; i < 4; ++i) put32(b, base + 48 + 4 * i, s.mapUsed[i], big);
    for (size_t i = 0; i < 8; ++i) put32(b, base + 64 + 4 * i, s.ctlUsed[i], big);
    size_t at = base + 96;
    if (s.premiere) {
        putText(b, at, 256, s.title, big);
        putText(b, at + 256, 256, s.author, big);
        putText(b, at + 768, 256, s.copyright, big);
        at += 1024;
    } else {
        putText(b, at, 252, s.category, big);
        at += 256;
        putText(b, at, 256, s.title, big);
        putText(b, at + 256, 256, s.copyright, big);
        putText(b, at + 512, 256, s.author, big);
        at += 768;
    }
    for (size_t i = 0; i < 4; ++i, at += 256) putText(b, at, 256, s.mapLabel[i], big);
    for (size_t i = 0; i < 8; ++i, at += 256) putText(b, at, 256, s.ctlLabel[i], big);
    const std::array<std::string, 4> f = s.premiere ? std::array<std::string, 4>{s.formula[2], s.formula[1], s.formula[0], s.formula[3]} : s.formula;
    for (size_t i = 0; i < 4; ++i, at += 1024) std::memcpy(&b[at], f[i].data(), std::min<size_t>(f[i].size(), 1023));
    return b;
}

// Un .8bf de Windows : « MZ », du code factice, la ressource à une adresse quelconque, encore du remplissage
inline std::vector<uint8_t> plugin(const Spec& s)
{
    std::vector<uint8_t> b(0x1235, 0x90);
    b[0] = 'M', b[1] = 'Z';
    const std::vector<uint8_t> p = parm(s);
    b.insert(b.end(), p.begin(), p.end());
    b.insert(b.end(), 300, 0);
    return b;
}

inline std::string settings(const std::array<int, 8>& val, const std::array<std::string, 4>& formula)
{
    std::string out = "%RGB-1.0\r\n";
    for (int v : val) out += std::to_string(v) + "\r\n";
    for (const std::string& f : formula) out += f + "\r\n\r\n";
    return out;
}

} // namespace ffbuild

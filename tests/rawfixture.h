// Un DNG synthétique, sans vignette, une seule bande 16 bits et une mosaïque RGGB.
#pragma once
#include <cstdint>
#include <cstddef>
#include <array>
#include <functional>
#include <vector>

// Une autre image dans le même fichier : ses niveaux (0 à 65535), le neutre de la prise de vue et l'exposition de base
struct DngScene {
    std::function<unsigned(unsigned x, unsigned y)> level;
    std::array<double, 3> neutral{1, 1, 1};
    int exposure = 0;
    bool xtrans = false; // mosaïque de 6 × 6 (xtransColor) au lieu de RGGB
    unsigned width = 128, height = 96; // en RGGB
};

// Rouge, vert, bleu : 0, 1, 2
inline unsigned xtransColor(unsigned x, unsigned y)
{
    static constexpr const char* rows[] = {"GBGGRG", "RGRBGB", "GBGGRG", "GRGGBG", "BGBRGR", "GRGGBG"};
    const char c = rows[y % 6][x % 6];
    return c == 'R' ? 0 : c == 'G' ? 1 : 2;
}

// list2 et list3 : les listes d'opérations du fichier (OpcodeList2 et 3), si elles ne sont pas vides
inline std::vector<uint8_t> bayerDng(const std::vector<uint8_t>& list2 = {}, const std::vector<uint8_t>& list3 = {}, const DngScene& scene = {})
{
    const unsigned w = scene.xtrans ? 576 : scene.width, h = scene.xtrans ? 528 : scene.height, data = 1024; // LibRaw refuse une petite image X-Trans
    std::vector<uint8_t> bytes(data + w * h * 2 + list2.size() + list3.size());
    auto put = [&](size_t at, unsigned v, int n = 4) {
        for (int i = 0; i < n; ++i)
            bytes[at + i] = uint8_t(v >> (8 * i));
    };
    put(0, 0x002a4949);
    put(4, 8);
    unsigned count = 0;
    auto tag = [&](unsigned id, unsigned type, unsigned n, unsigned value) {
        const auto at = 10 + 12 * count++;
        put(at, id, 2);
        put(at + 2, type, 2);
        put(at + 4, n);
        put(at + 8, value);
    };
    tag(254, 4, 1, 0);
    tag(256, 4, 1, w);
    tag(257, 4, 1, h);
    tag(258, 3, 1, 16);
    tag(259, 3, 1, 1);
    tag(262, 3, 1, 32803);
    tag(271, 2, 8, 512);
    tag(272, 2, 8, 528);
    tag(273, 4, 1, data);
    tag(274, 3, 1, 1);
    tag(277, 3, 1, 1);
    tag(278, 4, 1, h);
    tag(279, 4, 1, w * h * 2);
    tag(284, 3, 1, 1);
    tag(33421, 3, 2, scene.xtrans ? 0x00060006 : 0x00020002);
    tag(33422, 1, scene.xtrans ? 36 : 4, scene.xtrans ? 760 : 0x02010100);
    tag(50706, 1, 4, 0x00000401);
    tag(50707, 1, 4, 0x00000101);
    tag(50708, 2, 8, 528);
    tag(50710, 1, 3, 0x00020100);
    tag(50711, 3, 1, 1);
    tag(50714, 3, 1, 0);
    tag(50717, 4, 1, 65535);
    tag(50721, 10, 9, 600);
    tag(50728, 5, 3, 700);
    tag(50730, 10, 1, 730);
    tag(50778, 3, 1, 21);
    if (!list2.empty()) tag(51009, 7, unsigned(list2.size()), data + w * h * 2);
    if (!list3.empty()) tag(51022, 7, unsigned(list3.size()), unsigned(data + w * h * 2 + list2.size()));
    for (size_t i = 0; i < list2.size(); ++i) bytes[data + w * h * 2 + i] = list2[i];
    for (size_t i = 0; i < list3.size(); ++i) bytes[data + w * h * 2 + list2.size() + i] = list3[i];
    put(8, count, 2);
    for (unsigned i = 0; i < 7; ++i) {
        bytes[512 + i] = "Imagine"[i];
        bytes[528 + i] = "TestCam"[i];
    }
    for (unsigned i = 0; i < 9; ++i) {
        put(600 + 8 * i, i % 4 == 0 ? 1 : 0);
        put(604 + 8 * i, 1);
    }
    for (unsigned i = 0; i < 3; ++i) {
        put(700 + 8 * i, unsigned(scene.neutral[i] * 1000 + .5));
        put(704 + 8 * i, 1000);
    }
    put(730, unsigned(scene.exposure));
    put(734, 1);
    for (unsigned i = 0; scene.xtrans && i < 36; ++i) bytes[760 + i] = uint8_t(xtransColor(i % 6, i / 6));
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x)
            put(data + 2 * (y * w + x), scene.level ? scene.level(x, y) : 3000 + 300 * x + 12 * y, 2);
    return bytes;
}

// Image aplatie d'un document sur du papier blanc, en 8 bits, dans les couches que prend un PDF ou une imprimante : RVB, gris
// ou CMJN. Les valeurs restent celles du document (règles de PhotoCraft, crates/io/src/pdf.rs et cmd/print_cmds.rs), ou
// passent une fois aplaties dans un autre profil.
#pragma once

#include "color.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <vector>

namespace img {

class Document;
struct DocumentColor;

struct PaperImage {
    int width = 0, height = 0;
    int channels = 3;          // 1 : gris, 3 : RVB, 4 : CMJN (0 : pas d'encre)
    std::vector<uint8_t> px;   // ligne après ligne
    IccProfilePtr profile;     // celui à incorporer ; nullptr : le document n'en a pas
    bool empty() const { return px.empty(); }
};

// Couches de l'image aplatie : Lab, Multicouche, Couleurs indexées et une bichromie avec ses encres sont en RVB
int paperChannels(const DocumentColor& c);
// Profil à incorporer (celui du document, à la courbe du sRVB en 32 bits par couche), et profil dans lequel lire les valeurs
IccProfilePtr paperProfile(const DocumentColor& c);
IccProfilePtr paperSource(const DocumentColor& c);
// Une couleur de calque (RVB de l'image affichable, et ses encres si elle en a) dans ces couches
std::vector<double> paperColor(const DocumentColor& c, const std::array<float, 3>& rgb, const std::array<float, 4>* inks = nullptr);
// Le rectangle r, qui peut sortir du document (blanc). to : conversion de paperSource() vers un autre profil, faite sur les
// valeurs exactes ; l'image n'a alors pas de profil, l'appelant pose le sien. cleanPaper : le blanc reste sans encre
PaperImage paperImage(const Document& doc, Rect r, const ColorTransformPtr& to = nullptr, bool cleanPaper = false);

} // namespace img

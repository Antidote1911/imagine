#pragma once
// Écriture d'un PDF d'images : une page par image, à la résolution donnée, comme les pages que PhotoCraft
// écrit pour Fichier › Exportation › Plans de travail en PDF… (règles de PhotoCraft).

#include "color.h"

#include <cstdint>
#include <string>
#include <vector>

namespace img {

struct PdfPage {
    int width = 0, height = 0;
    std::vector<uint8_t> rgb;   // RVB non prémultiplié, ligne après ligne (encodage ZIP : sans perte)
    std::string jpeg;           // sinon : l'image déjà codée en JPEG (encodage JPEG), à la même taille
    // Facultatif : la transparence (un octet par pixel), écrite en masque doux ; les couleurs sont alors déjà sur du
    // blanc (/Matte) : un lecteur qui ignore le masque montre une page blanche
    std::vector<uint8_t> alpha;
    IccProfilePtr profile; // RVB, incorporé (ICCBased) ; nullptr : RVB du périphérique
    double dpi = 72; // la page mesure pixels / dpi × 72 points
};

// Écrit les pages dans l'ordre donné. Faux si le fichier ne peut pas être écrit ou si une page est vide.
bool writeImagePdf(const std::string& path, const std::vector<PdfPage>& pages, const std::string& title = {});

// Le même document, en mémoire (pour les tests)
std::string imagePdf(const std::vector<PdfPage>& pages, const std::string& title = {});

} // namespace img

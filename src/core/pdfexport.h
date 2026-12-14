#pragma once
// Écriture d'un PDF d'images : une page par image, à 72 ppp (un pixel = un point), comme les pages que Photoshop
// écrit pour Fichier › Exportation › Plans de travail vers PDF… (règles de PhotoCraft).

#include <cstdint>
#include <string>
#include <vector>

namespace img {

struct PdfPage {
    int width = 0, height = 0;
    std::vector<uint8_t> rgb;   // RVB non prémultiplié, ligne après ligne (encodage ZIP : sans perte)
    std::string jpeg;           // sinon : l'image déjà codée en JPEG (encodage JPEG), à la même taille
    std::vector<uint8_t> alpha; // facultatif : la transparence (un octet par pixel), écrite en masque doux
};

// Écrit les pages dans l'ordre donné. Faux si le fichier ne peut pas être écrit ou si une page est vide.
bool writeImagePdf(const std::string& path, const std::vector<PdfPage>& pages, const std::string& title = {});

// Le même document, en mémoire (pour les tests)
std::string imagePdf(const std::vector<PdfPage>& pages, const std::string& title = {});

} // namespace img

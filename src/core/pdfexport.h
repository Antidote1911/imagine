#pragma once
// Écriture d'un PDF d'images : une page par image, à la résolution donnée, comme les pages que PhotoCraft
// écrit pour Fichier › Exportation › Plans de travail en PDF… (règles de PhotoCraft).

#include "color.h"
#include "pdfwriter.h"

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
    IccProfilePtr profile; // RVB, incorporé (ICCBased) s'il peut l'être ; nullptr : RVB du périphérique
    double dpi = 72; // la page mesure pixels / dpi × 72 points
    std::vector<PdfPlate> plates; // les tons directs, en surimpression par-dessus l'image ; la première imprimée dessous
};

// Les octets de ce profil qu'une page RVB peut incorporer : un profil de couleurs RVB des versions 2 ou 4, coupé à la taille qu'il
// déclare, dont chaque balise tient dans cette taille. Vide sinon : la page reste en RVB du périphérique (PhotoCraft #13653)
std::vector<uint8_t> pdfRgbProfile(const IccProfilePtr& p);

// Écrit les pages dans l'ordre donné, avec ce paquet de métadonnées s'il y en a un. Faux si le fichier ne peut pas être écrit ou si une page est vide.
bool writeImagePdf(const std::string& path, const std::vector<PdfPage>& pages, const std::string& title = {}, const std::string& xmp = {});

// Le même document, en mémoire (pour les tests)
std::string imagePdf(const std::vector<PdfPage>& pages, const std::string& title = {}, const std::string& xmp = {});

} // namespace img

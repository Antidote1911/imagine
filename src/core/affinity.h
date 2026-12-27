// Documents Affinity (.af, .afphoto, .afdesign, .afpub), en lecture seule (PhotoCraft crates/io/src/affinity.rs et
// craft-libs crates/affinity, portage de la lecture afread, MIT). Pages et plans de travail, calques et groupes, courbes, formes,
// textes, images et masques deviennent des calques d'Imagine, dans le mode et la
// profondeur du document (en RVB 8 bits s'il devait y perdre un calque de réglage) ; ce qui n'est pas repris est dit dans warnings.
// Un document natif illisible s'ouvre par son aperçu incorporé, un petit PNG à plat.
#pragma once

#include "document.h"

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

namespace img {

struct AffinityOptions {
    // Un fichier d'image incorporé, en document ; rien s'il ne se décode pas
    std::function<std::optional<Document>(const std::vector<uint8_t>& file)> openImage;
    // Un JPEG ou un PNG en RVBA 8 bits à alpha droit, seulement s'il a exactement cette taille ; vide sinon
    std::function<std::vector<uint8_t>(const std::vector<uint8_t>& file, uint32_t width, uint32_t height)> imagePixels;
    // Hauteur de ligne d'une police pour un corps de 1 (interlignage automatique d'Affinity) ; 0 si elle n'est pas connue
    std::function<double(const std::string& family, const std::string& style)> lineHeight;
    // Hauteur que prend un texte de paragraphe, pour ceux qui sont centrés ou en bas de leur cadre
    std::function<double(const TextContent& text)> textHeight;
};

struct AffinityResult {
    bool ok = false;
    bool preview = false; // seul l'aperçu incorporé a pu être lu
    Document doc;
    std::string error;
    std::vector<std::string> warnings;
};

bool isAffinity(const uint8_t* data, size_t size); // par la signature
inline constexpr const char* kAffinitySuffixes[] = {"af", "afphoto", "afdesign", "afpub"};

// Les calques de texte n'ont pas encore leurs pixels : l'interface les dessine. Sous une CancelScope, lance Cancelled
AffinityResult readAffinity(const uint8_t* data, size_t size, const AffinityOptions& options);
// Le PNG de l'aperçu incorporé et sa taille, ses blocs vérifiés ; rien et la raison s'il n'y en a pas de lisible
struct AffinityPreview {
    std::vector<uint8_t> png;
    uint32_t width = 0, height = 0;
};
std::optional<AffinityPreview> affinityPreview(const uint8_t* data, size_t size, std::string& error);

} // namespace img

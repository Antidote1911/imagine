#pragma once

#include "blend.h"
#include "tilebuffer.h"

#include <optional>
#include <string>

namespace img {

// Surface de pixels posée dans le document : le pixel (0, 0) du tampon se trouve en (x, y), et le tampon
// peut dépasser du document. Les outils de peinture travaillent sur une surface : un calque ou son masque.
struct Plane {
    int x = 0, y = 0;
    TileBuffer pixels;

    // Zone occupée dans le document (alignée sur les tuiles).
    Rect bounds() const { return pixels.bounds().translated(x, y); }
    Rgba8 pixelAt(int docX, int docY) const { return pixels.pixel(docX - x, docY - y); }
};

// Masque de fusion : une image en niveaux de gris (gris opaque dans les trois couches), 255 laisse voir le
// calque, 0 le cache. Hors de ses tuiles, il vaut partout la valeur de remplissage du tampon.
struct LayerMask : Plane {
    bool enabled = true; // désactivé : le calque s'affiche en entier (Maj + clic sur la vignette)
    bool linked = true;  // lié : il suit les déplacements et transformations du calque

    explicit LayerMask(uint8_t outside = 255) { pixels.setFillValue({outside, outside, outside, 255}); }
    uint8_t outside() const { return pixels.fillValue().r; }
    uint8_t value(int docX, int docY) const { return pixelAt(docX, docY).r; }
};

// Verrous du panneau Calques (bits de Layer::locks).
enum Lock : uint8_t {
    LockTransparency = 1, // « Verrouiller les pixels transparents » : la peinture garde l'alpha
    LockPixels = 2,       // « Verrouiller les pixels de l'image » : pas de peinture
    LockPosition = 4,     // « Verrouiller la position » : pas de déplacement ni de transformation
    LockAll = 8,          // « Tout verrouiller » : les trois, plus le mode de fusion et l'opacité
};

// Calque de pixels. La copie est légère (tuiles partagées).
struct Layer : Plane {
    std::string name; // UTF-8
    bool visible = true;
    uint8_t opacity = 255;
    BlendMode blend = BlendMode::Normal;
    uint8_t locks = 0;
    std::optional<LayerMask> mask;
    // Groupe : entrée sans pixels de la pile ; ses enfants sont les calques juste en dessous (Document).
    bool group = false;
    bool expanded = true; // groupe ouvert dans le panneau Calques
    int depth = 0;        // 0 : niveau supérieur ; un enfant a la profondeur de son groupe plus un
    bool selected = false; // sélectionné avec le calque actif dans le panneau Calques (pas enregistré)
    // Calque « Arrière-plan » de Photoshop : toujours en bas de la pile, opaque, en mode Normal, sans masque
    bool background = false;

    // Le calque « Arrière-plan » a toujours ses pixels transparents et sa position verrouillés
    bool transparencyLocked() const { return background || (locks & (LockTransparency | LockAll)); }
    bool pixelsLocked() const { return locks & (LockPixels | LockAll); }
    bool positionLocked() const { return background || (locks & (LockPosition | LockAll)); }
};

} // namespace img

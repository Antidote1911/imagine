// Pixels d'un calque dans le format du document (16 ou 32 bits par couche, CMJN, Lab, niveaux de gris).
//
// Tout le logiciel lit et écrit l'image RVBA 8 bits prémultipliée des tuiles (Tile::px). Dans un document d'un autre
// format, une tuile garde en plus ses valeurs exactes (Tile::native) ; px en est alors l'image affichable. Quand du
// code écrit dans px, TileBuffer::writable() retient l'image d'avant : settle() compare ensuite les deux et ne recalcule
// que les pixels changés, tous les autres gardent leur valeur exacte. Les fonctions qui savent travailler dans le format
// du document lisent et écrivent directement ces valeurs (readNative, writeNative).
#pragma once

#include "color.h"
#include "tilebuffer.h"

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace img {

// Image › Mode › Table des couleurs : palette d'un document en couleurs indexées (256 entrées au plus)
struct ColorTable {
    std::vector<std::array<uint8_t, 3>> colors;
    int transparent = -1; // entrée montrée transparente ; -1 : aucune
    bool operator==(const ColorTable&) const = default;
};

// Image › Mode › Bichromie : 1 à 4 encres sur du papier blanc. Les pixels restent en gris.
struct DuotoneInk {
    std::string name;
    std::array<float, 3> color{0, 0, 0}; // couleur de l'encre pleine (sRVB, 0 à 1)
    std::vector<std::array<float, 2>> curve{{0.f, 0.f}, {1.f, 1.f}}; // densité du gris vers densité de l'encre
    float density(float grayDensity) const;
    bool operator==(const DuotoneInk&) const = default;
};
struct Duotone {
    std::vector<DuotoneInk> inks;
    std::vector<uint8_t> psdRaw; // données du PSD d'origine, réécrites telles quelles si les encres n'ont pas changé
    std::array<float, 3> render(float gray) const; // couleur imprimée d'un gris (0 noir, 1 blanc)
    bool operator==(const Duotone&) const = default;
};

// Ce que Image › Mode et Edition › Attribuer un profil règlent : dans le document, son historique et son fichier
class Mask;

struct DocumentColor {
    PixelFormat format;
    IccProfilePtr profile;                   // nullptr : document sans profil
    std::shared_ptr<const CmykSpace> cmyk;   // tiré du profil (setProfile)
    std::shared_ptr<const ColorTable> table; // couleurs indexées
    std::shared_ptr<const Duotone> duotone;
    // Couleurs indexées : l'entrée de chaque pixel quand elle est connue (Table des couleurs › des entrées de même
    // couleur gardent leurs pixels). Une carte de la taille du document, en tuiles partagées : chaque état d'historique a la
    // sienne et un trait n'en copie que les tuiles peintes (ColorIndices de PhotoCraft). Une entrée n'est sûre que si sa
    // couleur dans la table est encore celle du pixel.
    std::shared_ptr<const Mask> indices;
    void setProfile(IccProfilePtr p)
    {
        profile = std::move(p);
        cmyk = cmykSpaceFor(profile);
    }
    bool operator==(const DocumentColor& o) const
    {
        const auto same = [](const auto& a, const auto& b) { return a == b || (a && b && *a == *b); };
        return format == o.format && profile == o.profile && same(table, o.table) && same(duotone, o.duotone);
    }
};
// Les documents 32 bits RVB et gris sont en lumière linéaire (règle de PhotoCraft)
inline bool linearLight(PixelFormat f) { return f.sample == SampleType::F32 && !f.coverage && (f.mode == ColorMode::Rgb || f.mode == ColorMode::Grayscale); }

// Valeurs exactes d'une tuile : couleurs puis alpha non prémultiplié, entrelacés, dans l'ordre des lignes
struct NativePixels {
    PixelFormat format;
    std::vector<uint8_t> px;
    explicit NativePixels(PixelFormat f) : format(f), px(static_cast<size_t>(kTile) * kTile * static_cast<size_t>(f.pixelBytes()), 0) {}
    uint8_t* at(int x, int y) { return px.data() + (static_cast<size_t>(y) * kTile + static_cast<size_t>(x)) * static_cast<size_t>(format.pixelBytes()); }
    const uint8_t* at(int x, int y) const { return const_cast<NativePixels*>(this)->at(x, y); }
};

// Un pixel du document (normalisé, alpha non prémultiplié) vers l'image RVBA 8 bits prémultipliée, et retour
Rgba8 proxyPixel(const DocumentColor& c, const float* px);
void nativePixel(const DocumentColor& c, Rgba8 proxy, float* px);
// Retient les encres d'une couleur d'outil, montrée shown : settle() les rend telles quelles à ses pixels (CMJN seulement)
void keepInk(const DocumentColor& c, Rgba8 shown, const float* px);
bool inkKept(const DocumentColor& c, Rgba8 shown);
std::optional<std::array<float, 4>> keptInk(const DocumentColor& c, Rgba8 shown); // ces encres mêmes

// Tuile neuve à partir de ses valeurs exactes
std::shared_ptr<Tile> tileFromNative(std::shared_ptr<const NativePixels> native, const DocumentColor& c);
// Valeurs exactes d'une tuile, pixels modifiés compris ; nullptr pour une tuile absente
std::shared_ptr<const NativePixels> nativeOf(const Tile* t, const DocumentColor& c);

// La même, d'un tampon : une tuile absente d'un masque a sa valeur de remplissage (nullptr si elle est transparente)
std::shared_ptr<const NativePixels> nativeOf(const TileBuffer& b, int tx, int ty, const DocumentColor& c);
// Une tuile entière de cette valeur ; nullptr si elle est transparente
std::shared_ptr<const NativePixels> filledNative(Rgba8 fill, const DocumentColor& c);

// À l'ouverture d'un fichier, les tuiles d'une seule valeur : celles de même valeur n'en font qu'une
class PlainTiles {
public:
    std::shared_ptr<Tile> shared(std::shared_ptr<Tile> t);

private:
    std::map<std::vector<uint8_t>, std::shared_ptr<Tile>> known_;
};

// Rectangle en valeurs normalisées (format.channels() par pixel) ; hors des tuiles : la valeur de remplissage
void readNative(const TileBuffer& b, const DocumentColor& c, Rect r, float* out);
// La même sur plusieurs cœurs quand la zone est grande, tuile par tuile
void readNativeBands(const TileBuffer& b, const DocumentColor& c, Rect r, float* out);
void writeNative(TileBuffer& b, const DocumentColor& c, Rect r, const float* in);
// n pixels d'une tuile, de (x, y) vers la droite, en valeurs normalisées
void readNativeRow(const NativePixels& t, int x, int y, int n, float* out);

// Rectangle en RVBA flottant (4 valeurs par pixel), couleurs droites du document : linéaires en 32 bits RVB et gris,
// sRVB pour le CMJN et le Lab, R = V = B en gris. c nullptr : tampon RVB 8 bits, rendu en 0 à 1.
void readRgba(const TileBuffer& b, const DocumentColor* c, Rect r, float* out);
// Écrit le rectangle ; before (s'il est donné) : ce que readRgba avait rendu, les pixels égaux gardent leurs valeurs
// exactes (encres, Lab). Les tuiles où rien ne change ne sont pas touchées.
void writeRgba(TileBuffer& b, const DocumentColor* c, Rect r, const float* in, const float* before = nullptr);
// Une couleur sRVB (pipette, remplissage, effet) vers le RVB droit des tampons flottants du document
std::array<float, 3> documentRgb(const DocumentColor* c, const std::array<float, 3>& srgb);
// Les pixels de b en valeurs normalisées du format, sans calcul sur le RVB : fn(valeurs, nombre, x, y) par ligne
// (coordonnées du tampon), en parallèle par tuile. fn rend vrai si elle a changé quelque chose.
void mapNativeRows(TileBuffer& b, const DocumentColor& c, Rect area, const std::function<bool(float*, int, int, int)>& fn);

// Après une modification : donne leurs valeurs exactes aux pixels changés. before : le même tampon avant la modification
// (nullptr : inconnu) ; une tuile refaite par un calcul y retrouve les valeurs de ses pixels identiques. Les pixels
// changés prennent la couleur que le format peut montrer (gris, encres). Rend la zone dont l'image a changé.
Rect settle(TileBuffer& now, const TileBuffer* before, const DocumentColor& c);

class Document;
struct Layer;
struct AlphaChannel;
// Tous les calques du document, leurs masques et les couches alpha ; before, channels : les calques (retrouvés par leur
// uid) et les couches de l'état précédent de l'historique
Rect settle(Document& doc, const std::vector<Layer>* before, const std::vector<AlphaChannel>* channels = nullptr);

// ---------------------------------------------------------------- masques de fusion et couches alpha
// Dans un document 16 ou 32 bits par couche, leurs tuiles gardent aussi des valeurs exactes : un gris (0 caché, 1 visible)
// et un alpha toujours plein. La sélection, elle, reste en 8 bits (règle de PhotoCraft).
// Format de ces tuiles ; nullptr en 8 bits, où l'image suffit
const std::shared_ptr<const DocumentColor>& coverageColor(SampleType s);
// Met un masque à la profondeur to, d'où qu'il vienne, et donne leurs valeurs exactes à ses pixels changés ; before : le
// même masque avant la modification. Ses tuiles sont ensuite resserrées (TileBuffer::packGray)
void fitCoverage(TileBuffer& b, SampleType to, const TileBuffer* before = nullptr);
// Les valeurs exactes d'une tuile de masque au repos, avec leur alpha plein ; nullptr en 8 bits
std::shared_ptr<const NativePixels> grayNative(const GrayTile& g);
// L'inverse, pour un format coverageColor : la tuile au repos, ou nullptr si un alpha n'est pas plein
std::shared_ptr<Tile> grayTile(const NativePixels& n);
// Le même pour le masque filtrant d'un objet dynamique (partagé : recopié s'il change)
void fitFilterMask(Layer& l, SampleType to);
// n valeurs de la ligne y à partir de x (coordonnées du tampon), de 0 à 1, ou arrondies à 8 bits
void readCoverage(const TileBuffer& b, int x, int y, int n, float* out);
void readCoverage(const TileBuffer& b, int x, int y, int n, uint8_t* out);
// Pose des valeurs, r.w par ligne, à la profondeur to
void writeCoverage(TileBuffer& b, SampleType to, Rect r, const float* in);

// Convertit un tampon vers un autre format. t : conversion des couleurs d'un profil à l'autre ; nullptr : même mode,
// seule la profondeur change (avec le passage en lumière linéaire ou son inverse), ou formules sans profil
void convertNative(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, const ColorTransform* t = nullptr);
// La même chose avec une conversion quelconque des couleurs d'un pixel (l'alpha est gardé)
using PixelMap = std::function<void(const float* in, float* out)>;
void convertNative(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, const PixelMap& map);
// Vers un format de 8 bits, en arrondissant au hasard d'après la position du pixel (Convertir en profil › Simulation) ;
// x0, y0 : place du tampon dans le document
void convertDithered(TileBuffer& b, const DocumentColor& from, const DocumentColor& to, const ColorTransform& t, int x0, int y0);
// Une couleur de calque (remplissage, texte, effet : RVB de 0 à 1, dans l'espace de l'image affichable)
std::array<float, 3> convertColor(const std::array<float, 3>& c, const DocumentColor& from, const DocumentColor& to, const PixelMap& map);

} // namespace img

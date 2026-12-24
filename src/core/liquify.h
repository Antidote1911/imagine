// Filtre › Fluidité : un champ de déplacement dense modifié par des coups de forme, puis appliqué une fois au calque
// (règles de PhotoCraft, crates/algo/src/liquify.rs).
//
// Le champ garde, pour chaque nœud d'une grille régulière (un nœud tous les `cell` pixels du document), le décalage d
// tel que le pixel p de la sortie montre la source en p + d(p) (une application inverse : pas de trous). Chaque outil
// s'écrit « d'où vient la nouvelle sortie en p dans la sortie actuelle » : q = M(p) (Déformation avant : p − kΔ,
// Tourbillon : une rotation autour du centre de la forme, Contraction/Dilatation : une homothétie), d'où
// d'(p) = q + d(q) − p. Reconstruction ramène d vers zéro, Lissage le rapproche de sa moyenne locale ; le masque de
// blocage réduit la force de tous les outils.
#pragma once

#include "filter.h"
#include "types.h"

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace img {

struct Plane;
class Mask;

enum class LiquifyTool {
    ForwardWarp, // Déformation avant
    Reconstruct, // Reconstruction
    Smooth,      // Lissage
    TwirlCw,     // Tourbillon horaire (Alt : antihoraire)
    TwirlCcw,
    Pucker,      // Contraction
    Bloat,       // Dilatation
    PushLeft,    // Décalage à gauche
    PushRight,   // Décalage à gauche avec Alt : vers la droite du trait
    Freeze,      // Masque de blocage
    Thaw,        // Masque de libération
};

struct LiquifyBrush {
    LiquifyTool tool = LiquifyTool::ForwardWarp;
    double size = 100;     // diamètre (px)
    double density = 50;   // 0..100 : jusqu'où l'effet plein va vers le bord
    double pressure = 100; // 0..100 : force
    double rate = 80;      // 0..100 : vitesse des outils qui agissent sur place
};

// Force d'un tampon à la distance² t2 (en rayons, 0..1) pour la densité 0..1 : 1 au centre, 0 au bord, pente nulle au bord
double liquifyFalloff(double t2, double density);

class LiquifyField {
public:
    LiquifyField() = default;
    LiquifyField(Rect bounds, double cell);
    static double autoCell(Rect bounds); // 2 px par nœud jusqu'à 4 Mpx, 4 au-delà

    Rect bounds() const { return bounds_; }
    double cell() const { return cell_; }
    int width() const { return w_; }
    int height() const { return h_; }
    bool identity() const;
    float maxDisplacement() const;
    // Décalage bilinéaire en un point du document (nul hors du champ) ; masque de blocage (0 libre, 1 bloqué)
    std::array<double, 2> sample(double x, double y) const;
    float freezeAt(double x, double y) const;
    const std::vector<std::array<float, 2>>& displacement() const { return d_; }
    const std::vector<float>& freeze() const { return freeze_; }
    // Remplace les nœuds (maillage chargé) ; les tailles doivent être celles du champ
    void setNodes(std::vector<std::array<float, 2>> d, std::vector<float> freeze);
    // Le même champ, déplacé dans le document
    LiquifyField movedBy(int dx, int dy) const;
    // Le même champ agrandi de nœuds entiers (nuls) jusqu'à couvrir r ; lui-même s'il le couvre déjà
    LiquifyField covering(const Rect& r) const;

    // Coup de forme : begin au premier point, segment pour chaque point suivant (pression 0..1). Les tampons tombent
    // tous les vingtièmes de rayon le long du trait, d'un segment à l'autre. Rendent le rectangle du document changé.
    Rect strokeBegin(const LiquifyBrush& b, double x, double y, double pressure);
    Rect strokeSegment(const LiquifyBrush& b, double ax, double ay, double bx, double by, double pa, double pb);
    // Bouton Reconstruire… : ramène tout le champ non bloqué vers zéro de amount % ; Restaurer tout
    void reconstructAll(double amount);
    void restoreAll();
    // Options de masque : Masquer tout, Aucun, Inverser tout
    void freezeAll();
    void thawAll();
    void invertFreeze();
    // Options du masque : combine le masque de blocage avec une source (0..1 en un point du document) selon le mode
    // 0 Remplacer, 1 Ajouter, 2 Soustraire, 3 Intersection, 4 Inverser (la source inversée remplace le masque)
    void combineFreeze(const std::function<float(double x, double y)>& source, int mode);
    // Lasso de blocage : bloque (ou libère) les nœuds du contour fermé, points du document, règle pair-impair ; rend le
    // rectangle du document changé (vide sous trois points)
    Rect lassoFreeze(const std::vector<std::array<double, 2>>& points, bool freeze);

private:
    std::array<double, 2> nodePos(int i, int j) const;
    std::array<double, 2> toGrid(double x, double y) const;
    bool nodeSpan(double cx, double cy, double r, int& i0, int& j0, int& i1, int& j1) const;
    Rect dab(const LiquifyBrush& b, double cx, double cy, double dx, double dy, double pointPressure, double weight);

    Rect bounds_;
    double cell_ = 2;
    int w_ = 0, h_ = 0;
    std::vector<std::array<float, 2>> d_;
    std::vector<float> freeze_;
    // Trait en cours : fin du dernier segment, dernier tampon, distance parcourue depuis
    bool hasCursor_ = false;
    double endX_ = 0, endY_ = 0, lastX_ = 0, lastY_ = 0, carry_ = 0;
};

// Le maillage en texte, pour un filtre dynamique ou une action : les seuls nœuds touchés, exacts au bit près, comprimés (zlib)
struct LiquifyMesh {
    LiquifyField field;
    bool pinEdges = true;
};
std::string encodeLiquify(const LiquifyField& field, bool pinEdges);
std::optional<LiquifyMesh> decodeLiquify(std::string_view text); // rien si le texte est abîmé

// Applique le champ aux pixels (prémultipliés) : dans les bornes du champ, chaque pixel montre la source en p + d(p)
// (champ et source bicubiques) ; ailleurs, rien ne change. Bords verrouillés (pinEdges) : les pixels du bord se
// répètent ; sinon ce qui vient d'au-delà des bornes est transparent (Photoshop, « Verrouiller les bords » décochée)
void applyLiquify(Plane& plane, const LiquifyField& field, bool pinEdges = true);
// Le filtre sur un calque : dosé par la sélection (vide : tout), comme les autres filtres ; rend la zone modifiée
// Sur une image de flottants (w × h, son coin en x0, y0 du document), sans l'arrondir
void liquifyStraight(FloatImage& px, int w, int h, int x0, int y0, const LiquifyField& field, bool pinEdges);
Rect liquifyLayer(Plane& plane, const Mask& selection, const LiquifyField& field, bool pinEdges);

// Aperçu : la source réduite (RGBA prémultiplié, échelle scale, largeur w, hauteur h) vue à travers le champ, en
// bilinéaire ; seule la zone region (pixels de la source réduite) de dst est récrite
void liquifyPreview(const uint8_t* src, int w, int h, double scale, const LiquifyField& field, uint8_t* dst, Rect region, bool pinEdges = true);
// Le même calcul, rangé dans un tampon de la taille de region (vue agrandie : seule la partie visible, en pleine résolution)
void liquifyPreviewPart(const uint8_t* src, int w, int h, double scale, const LiquifyField& field, uint8_t* part, Rect partRect, Rect region,
                        bool pinEdges = true);

} // namespace img

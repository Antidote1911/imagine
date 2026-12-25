// Le PDF d'une page où l'interpréteur PostScript écrit ce que le programme peint (en-tête privé de core/postscript*.cpp ;
// porté de craft-libs, crates/ps/src/read/pdf.rs).
//
// Les tracés arrivent dans l'espace du périphérique (celui de l'EPS). Les masques s'appliquent au dernier moment : avant
// chaque peinture, ceux en vigueur sont comparés à ceux déjà écrits, et seule la différence est fermée (Q) ou ouverte (q W n).
#pragma once

#include "postscriptvm.h"

namespace img::ps {

inline constexpr size_t kMaxSpotSpaces = 256; // espaces de tons directs écrits ; les suivants se peignent dans leur espace de rechange
inline constexpr size_t kMaxColorants = 8;    // encres d'un espace DeviceN

struct PdfImage {
    enum class Space : uint8_t { Mask, Gray, Rgb, Cmyk };
    uint32_t w = 0, h = 0;
    int bpc = 8;
    Space space = Space::Gray;
    bool indexed = false; // space est alors celui de la palette
    size_t hival = 0;
    std::string lookup;
    std::vector<double> decode;
    std::string data;
    bool dct = false;     // data est un JPEG
    bool interpolate = false;
    std::vector<int> maskColors;     // les couleurs qui ne se peignent pas : un minimum et un maximum par couche
    std::shared_ptr<PdfImage> mask;  // ou un masque : seuls ses zéros se peignent
};

// Un dégradé dont les couleurs sont déjà calculées : le long de l'axe, sur une grille, ou une par sommet
struct PdfShading {
    enum class K : uint8_t { Function = 1, Axial = 2, Radial = 3, Triangles = 4, Coons = 6, Tensor = 7 };
    K k = K::Axial;
    std::vector<double> coords; // points de l'axe ou des cercles ; domaine d'une fonction
    M matrix;                   // Function
    bool extend[2] = {false, false};
    int comps = 3;              // 1, 3 ou 4
    std::string colors;         // 8 bits par couche
    size_t samples = 0;         // le long de l'axe, ou par côté de la grille
    std::optional<std::array<double, 4>> box;
    std::vector<Pt> points;
};

// Un ton direct (ou plusieurs), sa conversion échantillonnée dans son espace de rechange
struct SpotSpace {
    std::vector<std::string> names;
    int comps = 3;      // de l'espace de rechange
    size_t size = 2;    // échantillons par encre
    std::string samples;
    bool operator==(const SpotSpace&) const = default;
};

// La couleur d'une peinture : du périphérique, ou des teintes dans un ton direct
struct Ink {
    std::optional<size_t> spot;
    DevColor color;
    std::vector<double> tints;
    bool operator==(const Ink&) const = default;
};
struct Paint {
    Ink ink;
    bool overprint = false;
};

class Out {
public:
    explicit Out(Pt origin);
    void fill(const ClipPtr& clip, const SegPath& path, bool eo, const Paint& paint);
    void stroke(const GState& g, const SegPath& path, const Paint& paint);
    // cm : du carré unité à la page ; ink : la couleur d'un masque
    void image(const ClipPtr& clip, const M& cm, PdfImage img, const Ink* ink, bool overprint);
    void shade(const ClipPtr& clip, const SegPath* path, bool eo, const M& m, PdfShading s, bool overprint);
    std::optional<size_t> spotSpace(SpotSpace s); // un espace égal est partagé ; rien au-delà de kMaxSpotSpaces

    // Une cellule de motif : entre les deux, on peint dans son contenu à elle
    void beginCell();
    void dropCell(); // après une erreur
    size_t endCell(const std::array<double, 4>& box, Pt step, const M& matrix);
    void fillTiling(const ClipPtr& clip, const SegPath& path, bool eo, size_t n, bool overprint);

    size_t segments() const { return segments_; }
    // La page, et le travail que des motifs serrés et des mailles peuvent demander au rendu, compté comme les pas du programme
    void setPage(Pt size, uint64_t maxWork) { page_ = size, maxWork_ = static_cast<double>(maxWork); }
    bool painted() const { return painted_; }
    std::vector<uint8_t> finish(double width, double height);

private:
    struct State {
        std::optional<Ink> fill, stroke;
        bool overprint = false;
    };
    struct Page {
        std::string c;
        std::vector<ClipPtr> applied;
        State state;
        std::vector<State> saved;
    };
    struct Object {
        std::string dict; // sans les chevrons ni /Length
        std::string data; // le contenu d'un flux, déjà compressé
        bool stream = true;
    };
    void sync(const ClipPtr& clip);
    void path(const SegPath& p);
    void op(std::initializer_list<double> v, const char* name);
    void paintPath(bool eo, bool clip);
    void setInk(const Ink& ink, bool stroke);
    void setOverprint(bool on);

    Page p_;
    std::vector<Page> outer_; // les contenus en attente pendant une cellule
    std::vector<Object> images_, tilings_;
    std::vector<std::pair<Object, std::optional<Object>>> shadings_; // avec sa fonction, sauf une maille
    std::vector<SpotSpace> spots_;
    bool overprinted_ = false, painted_ = false;
    Pt origin_;
    size_t segments_ = 0;
    Pt page_{612, 792};
    double pageArea() const { return std::max(page_.x, 1.0) * std::max(page_.y, 1.0); }
    double work_ = 0, maxWork_ = 5e7;
    void addWork(double n);
    struct TileWork {
        double step = 1, cell = 1, inside = 0; // aires sur la page, et travail d'une cellule
    };
    std::vector<TileWork> tileWork_;
    std::vector<double> outerWork_; // au début de chaque cellule ouverte
};

} // namespace img::ps

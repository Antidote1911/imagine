#pragma once

#include "psdfile.h"

#include <memory>

// Plans d'un PSD lus et écrits par bandes : un très grand fichier ne passe jamais entier en mémoire.
namespace img::psd {

// Fichier lu ou écrit par morceaux, avec les mêmes contrôles de bornes que Reader.
class Cursor {
public:
    explicit Cursor(Extent e) : e_(std::move(e)) {}
    uint64_t remaining() const { return e_.size() - pos_; }
    // Les vues rendues ne valent que jusqu'à l'appel suivant
    View peek(uint64_t n); // n octets, ou ce qui reste
    View bytes(uint64_t n);
    Extent part(uint64_t n);
    void skip(uint64_t n) { part(n); }
    uint8_t u8() { return bytes(1)[0]; }
    uint16_t u16() { return Reader(bytes(2)).u16(); }
    uint32_t u32() { return Reader(bytes(4)).u32(); }
    int16_t i16() { return static_cast<int16_t>(u16()); }
    uint64_t length(bool big) { return big ? Reader(bytes(8)).u64() : u32(); }
    std::string tag() { return Reader(bytes(4)).tag(); }

private:
    Extent e_;
    uint64_t pos_ = 0, bufAt_ = 0;
    Bytes buf_;
};

// Décodage de « planes » plans à la suite, quelques rangées à la fois ; les rangées sont comptées d'un plan à l'autre.
class PlaneReader {
public:
    // Lance PsdError si les données ne peuvent pas tenir ces plans. clip : comme « clipped » de decodePlanes
    PlaneReader(uint16_t compression, Extent data, int width, int height, int planes, int depth, bool big, bool clip = false);
    ~PlaneReader();
    PlaneReader(PlaneReader&&) noexcept;
    // Les rangées first à first + n - 1, serrées. En ZIP, jamais avant celles déjà lues
    void rows(size_t first, size_t n, uint8_t* out);
    size_t rowBytes() const { return row_; }
    size_t clipped() const { return clipped_; } // rangées RLE ramenées à leur largeur
    bool sequential() const { return zip_ != nullptr; }

private:
    struct Inflate;
    Compression c_;
    Extent data_;
    size_t row_ = 0, rows_ = 0, clipped_ = 0;
    int width_, depth_;
    bool clip_;
    std::vector<uint64_t> at_; // RLE : début de chaque rangée, et la fin
    std::unique_ptr<Inflate> zip_;
    Bytes hold_;
};

// Un plan à écrire, demandé par bandes : rows(y, n, out) donne n rangées du fichier.
struct PlaneSource {
    int width = 0, height = 0, depth = 8;
    std::function<void(int y, int n, uint8_t* out)> rows;
};
// Un plan déjà compressé, par bandes. counts : octets de chaque rangée RLE
struct PackedPlane {
    std::vector<uint32_t> counts;
    std::vector<Bytes> bands;
};
void packBand(PackedPlane& plane, Compression c, View raw, size_t row, bool big); // Raw ou Rle

// L'écriture n'a pas abouti : disque plein, fichier retiré… Rien à voir avec ce que le format sait tenir.
struct SinkError {};

class Output {
public:
    // limit : taille à ne pas dépasser, sinon PsdError
    Output(const PsdSink& sink, uint64_t limit) : sink_(sink), limit_(limit) {}
    uint64_t pos() const { return pos_; }
    void put(View v);
    void patch(uint64_t at, View v);
    void truncate(uint64_t size);
    // Une longueur, remplie par end() une fois le contenu écrit
    uint64_t begin(bool big);
    void end(uint64_t start, bool big, bool intel = false);

private:
    const PsdSink& sink_;
    uint64_t limit_, pos_ = 0;
};

// Compression puis données d'un plan, comme encodeChannel : une rangée RLE trop longue fait écrire le plan tel quel
// intel : sa compression et les longueurs de ses rangées en ordre Intel, pour un TIFF
void writePlane(Output& out, Compression c, const PlaneSource& plane, bool big, bool intel = false);
void reverseEach(std::span<uint8_t> bytes, size_t width); // chaque nombre de width octets
// Les plans de l'image fusionnée, dans l'ordre ; Raw ou Rle
struct MergedPlane {
    PlaneSource source; // sans rows : packed
    PackedPlane packed;
};
void writeMerged(Output& out, Compression c, const std::vector<MergedPlane>& planes, bool big);

using img::memorySink;

} // namespace img::psd

#pragma once

#include "psdio.h"
#include "psdsource.h"

#include "../types.h"

#include <memory>
#include <optional>

// Structures d'un fichier PSD ou PSB, sans rien savoir de Document : sections, enregistrements de
// calques, blocs étiquetés, plans compressés. La correspondance est dans psdimport.cpp et psdexport.cpp.
namespace img::psd {

enum class Mode : uint16_t { Bitmap = 0, Gray = 1, Indexed = 2, Rgb = 3, Cmyk = 4, Multichannel = 7, Duotone = 8, Lab = 9 };

constexpr int kMaxSide = 300000; // au-delà, aucun lecteur ne suit
constexpr int kMaxGroupDepth = 100; // groupes l'un dans l'autre, à la lecture comme à l'écriture
constexpr int kMaxPsdSide = 30000; // plus grand : PSB obligatoire
constexpr int kMaxChannels = 56; // la transparence de l'image fusionnée en plus

struct Header {
    bool big = false; // PSB
    int channels = 0, width = 0, height = 0, depth = 8;
    Mode mode = Mode::Rgb;
    int colorChannels() const; // 0 pour le multicanal
    size_t rowBytes(int width) const { return (static_cast<size_t>(width) * static_cast<size_t>(depth) + 7) / 8; }
};

using SharedBytes = std::shared_ptr<const Bytes>;

struct Resource {
    bool operator==(const Resource&) const = default;
    uint16_t id = 0;
    Bytes name; // Mac Roman, tel quel
    SharedBytes data;
};

struct Block {
    bool operator==(const Block&) const = default;
    std::string sig = "8BIM", key;
    SharedBytes data;
};
SharedBytes share(Bytes b);
const Block* findBlock(const std::vector<Block>& blocks, std::string_view key);

// Suite d'octets du fichier lu : dans un tampon, ou encore sur le disque.
class Extent {
public:
    Extent() = default;
    explicit Extent(View v) : memory_(v), size_(v.size()) {}
    Extent(const PsdSource& s, uint64_t at, uint64_t size);
    uint64_t size() const { return size_; }
    bool inMemory() const { return !source_; }
    // Lancent PsdError au-delà de la fin, ou si le disque ne répond pas
    Extent part(uint64_t from, uint64_t n) const;
    View bytes(uint64_t from, uint64_t n, Bytes& hold) const; // hold garde ce qui est lu du disque
    Bytes copy() const;

private:
    View memory_;
    const PsdSource* source_ = nullptr;
    uint64_t at_ = 0, size_ = 0;
};
struct PlaneSource;
struct MergedPlane;

enum class Compression : uint16_t { Raw = 0, Rle = 1, Zip = 2, ZipPrediction = 3 };

struct Channel {
    int id = 0;
    uint16_t compression = 0;
    View data; // dans le fichier lu, ou dans « own »
    Bytes own;
    Extent stored; // données d'un fichier lu par morceaux ; « data » est alors vide
    std::shared_ptr<const PlaneSource> plane; // à l'écriture : pixels compressés au moment d'écrire le fichier
    Extent packed() const { return stored.size() ? stored : Extent(data); }
    Channel() = default;
    Channel(Channel&&) = default;
    Channel& operator=(Channel&&) = default;
    Channel(const Channel&) = delete; // « data » pointerait dans l'original
    Channel& operator=(const Channel&) = delete;
};

struct MaskRecord {
    Rect rect;
    uint8_t background = 255;
    uint8_t flags = 0;
    // Masque de pixels d'un calque qui a aussi un masque vectoriel : son rectangle et ses réglages à lui.
    struct Real {
        Rect rect;
        uint8_t background = 255, flags = 0;
    };
    std::optional<Real> real;
    std::optional<uint8_t> userDensity, vectorDensity;
    std::optional<double> userFeather, vectorFeather;
};
namespace maskflag {
enum : uint8_t { NotLinked = 1, Disabled = 2, Invert = 4, FromVector = 8, Parameters = 16 };
}
namespace layerflag {
enum : uint8_t { TransparencyLocked = 1, Hidden = 2, Bit4Useful = 8, PixelsIrrelevant = 16, HasEffects = 32 };
}

struct LayerRecord {
    Rect rect;
    std::vector<Channel> channels;
    std::string blend = "norm";
    uint8_t opacity = 255, clipping = 0, flags = layerflag::Bit4Useful;
    std::optional<MaskRecord> mask;
    Bytes ranges;
    Bytes name; // Mac Roman
    std::vector<Block> blocks;
    std::vector<std::string> aside; // clés des blocs dans l'autre ordre d'octets, écartés

    const Block* block(std::string_view key) const { return findBlock(blocks, key); }
    const Channel* channel(int id) const;
    std::string unicodeName() const;
    // lsct ou lsdk : 0 calque, 1 groupe ouvert, 2 fermé, 3 fin de groupe.
    int section() const;
};

int groupDepth(const std::vector<LayerRecord>& layers); // le plus de groupes l'un dans l'autre

struct File {
    Header header;
    Bytes colorModeData;
    std::vector<Resource> resources;
    bool hasLayers = false;
    bool mergedAlpha = false;
    std::vector<LayerRecord> layers; // du bas vers le haut
    std::string layerError; // calques présents mais illisibles
    Bytes globalMask;
    std::vector<Block> blocks; // globaux, sans ceux des calques
    std::vector<std::string> aside; // de même que LayerRecord::aside
    uint16_t mergedCompression = 0;
    View merged;
    Bytes mergedOwn;
    Extent mergedStored; // de même que Channel::stored
    std::vector<MergedPlane> mergedPlanes; // à l'écriture, s'il y en a : à la place de « merged »
    Extent mergedPacked() const { return mergedStored.size() ? mergedStored : Extent(merged); }

    File();
    ~File();
    File(File&&) noexcept;
    File& operator=(File&&) noexcept;

    const Resource* resource(uint16_t id) const;
    const Block* block(std::string_view key) const { return findBlock(blocks, key); }
};

bool isPsd(View data);
// Masque avec réglages : le masque de pixels propre au calque y est-il avant eux ? Vrai ou faux dans les deux ordres d'octets
bool realBeforeParameters(View mask);
Header parseHeader(Reader& r);
// Lance PsdError si l'en-tête ou une section est illisible ; des calques illisibles laissent l'image fusionnée.
enum class ReadMode { Document, MergedOnly };
File parseFile(View data, ReadMode mode = ReadMode::Document);
// source reste à garder tant que le File sert : les pixels n'y sont lus qu'à la demande
File parseFile(const PsdSource& source, ReadMode mode = ReadMode::Document);
uint64_t pixelMemory(const File& f); // que ses pixels prendront une fois ouverts (psdimport.cpp)
Bytes writeFile(const File& f);
class Output;
void writeFile(Output& out, const File& f);
Bytes imageSourceData(const File& f);
// Pour une pile en ordre Intel (tifflayers.cpp) : convertissent en place des blocs entiers, et une liste de calques dont ils rendent
// les rangées de chaque plan
struct IntelOrder {
    std::function<void(Bytes&)> blocks;
    std::function<std::vector<int>(Bytes&)> list;
};
void imageSourceData(Output& out, const File& f, const IntelOrder* intel = nullptr);
void writeResources(Writer& w, const File& f);

// Plans décompressés : gros-boutiste, rangées serrées, « planes » plans à la suite.
// clipped : pour les pixels de calque seulement, couper les paquets RLE complets trop longs et compter les rangées touchées.
Bytes decodePlanes(uint16_t compression, View data, int width, int height, int planes, int depth, bool big, size_t* clipped = nullptr);
Bytes encodePlanes(Compression c, View raw, int width, int height, int planes, int depth, bool big);
Channel encodeChannel(int id, Compression c, View raw, int width, int height, int depth, bool big);

Bytes deflateBytes(View raw);
Bytes inflateBytes(View data, size_t expected);

// Clés dont la longueur fait 64 bits dans un PSB.
bool longLength(std::string_view key);

} // namespace img::psd

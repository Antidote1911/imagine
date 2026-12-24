// Fichier d'échange : les tuiles que seuls d'anciens états d'historique tiennent y attendent quand la mémoire manque (règles de
// PhotoCraft : crates/raster/src/spill.rs, scratch_file.rs et docs/scratch-disks.md).
//
// Un fichier par dossier, illisible aux autres et effacé du dossier dès sa création : rien ne reste, même après un plantage. Chaque
// tuile y prend une place de 4 Kio ou plus, compressée (blocs LZ4) et contrôlée par un CRC-32 à la relecture.
// Seul History (coldTiles, putAway) décide quelles tuiles partent, dans le fil de l'interface ; l'écriture se fait dans un autre fil.
#pragma once

#include "mask.h"
#include "nativepixels.h"
#include "tilebuffer.h"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <vector>

namespace img {

class ScratchFile {
public:
    struct Extent {
        uint64_t at = 0, taken = 0; // taken : multiple de 4 Kio
        uint32_t size = 0, crc = 0;
    };
    // nullptr si le dossier refuse. Les fichiers d'un Imagine disparu avant d'avoir effacé le sien sont retirés du dossier
    static std::shared_ptr<ScratchFile> create(const std::filesystem::path& folder, std::string& error);
    ~ScratchFile();
    ScratchFile(const ScratchFile&) = delete;
    ScratchFile& operator=(const ScratchFile&) = delete;

    // write et trim : dans un seul fil à la fois ; read et free : dans n'importe lequel
    std::optional<Extent> write(std::span<const uint8_t> bytes, std::string& error);
    void trim(); // rend au disque la fin du fichier qui ne sert plus
    bool read(const Extent& e, std::vector<uint8_t>& out) const;
    void free(const Extent& e);
    uint64_t used() const { return used_; } // octets pris par les tuiles
    uint64_t size() const { return size_; } // du fichier

    intptr_t handle() const { return handle_; } // pour les essais, qui abîment une tuile

private:
    ScratchFile() = default;
    bool transfer(uint64_t at, uint8_t* p, size_t n, bool out) const;

    intptr_t handle_ = -1;
    std::filesystem::path linked_; // le nom n'a pas pu être effacé : il l'est à la fin
    std::mutex lock_;
    std::map<uint64_t, uint64_t> freeAt_;               // place, taille
    std::set<std::pair<uint64_t, uint64_t>> freeSizes_; // taille, place
    uint64_t end_ = 0;
    std::atomic<uint64_t> used_ = 0, size_ = 0;
};

// Où sont les pixels d'une tuile partie : sa place se libère avec le dernier qui la tient
struct SpilledTile {
    enum Part { Px, Native, Proxy, Gray, Parts };
    std::shared_ptr<ScratchFile> file;
    ScratchFile::Extent extent;
    std::array<uint32_t, Parts> raw{}, stored{}; // tailles ; égales : tel quel
    PixelFormat format;                          // de Tile::native
    int grayBytes = 1;

    SpilledTile() = default;
    ~SpilledTile()
    {
        if (extent.taken) file->free(extent);
    }
    SpilledTile(const SpilledTile&) = delete;
    SpilledTile& operator=(const SpilledTile&) = delete;
};

size_t tileBytes(const Tile& t); // mémoire de ses pixels
inline size_t tileBytes(const MaskTile& t) { return t.v.size(); }
// Ses pixels ne sont partagés avec aucune autre tuile : les retirer libère leur mémoire, et personne d'autre ne les lit
bool ownsPixels(const Tile& t);

// Les pixels retirés d'une tuile, à libérer hors du fil de l'interface
struct LoosePixels {
    std::vector<std::vector<uint8_t>> px;
    std::vector<std::shared_ptr<const NativePixels>> native;
    std::vector<std::shared_ptr<const std::vector<uint8_t>>> proxy;
    std::vector<std::shared_ptr<const GrayTile>> gray;
    void release(); // rend aussi leurs pages au système
};
void takePixels(Tile& t, std::shared_ptr<const SpilledTile> away, LoosePixels& out);
void takePixels(MaskTile& t, std::shared_ptr<const SpilledTile> away, LoosePixels& out);
// Relit les pixels d'une tuile partie, que personne d'autre ne regarde. Faux si le disque ne les rend pas : la tuile reste partie
bool fetchPixels(Tile& t);
bool fetchPixels(MaskTile& t);

// Un dossier, ses limites et ses refus. Dans un seul fil à la fois
class ScratchStore {
public:
    struct Space {
        uint64_t available = 0, total = 0;
    };
    // nullopt : le système ne le dit pas, la réserve ne compte alors pas
    std::function<std::optional<Space>(const std::filesystem::path&)> space = volumeSpace;
    static std::optional<Space> volumeSpace(const std::filesystem::path& folder);
    // max(1 Gio, 5 % du disque) reste toujours libre
    static uint64_t reserve(const Space& s);

    // limit : taille du fichier en octets, 0 sans limite. Un autre dossier prend un nouveau fichier ; les tuiles de l'ancien y restent
    void configure(const std::filesystem::path& folder, uint64_t limit);
    // nullptr : refusé (error dit pourquoi), la tuile reste en mémoire. Le nouvel essai attend alors 1 s, puis le double, 60 s au plus
    std::shared_ptr<const SpilledTile> put(const Tile& t);
    std::shared_ptr<const SpilledTile> put(const MaskTile& t);
    void trim();
    bool paused() const { return paused_; }
    std::chrono::milliseconds retryIn() const; // 0 : tout de suite
    enum class Refusal { None, Folder, Full, Limit, Write };
    Refusal refusal() const { return refusal_; }
    const std::string& error() const { return error_; } // du système, peut être vide
    const std::shared_ptr<ScratchFile>& file() const { return file_; }
    bool measured() const { return measured_; }

private:
    bool ready();
    void pack(SpilledTile& out, SpilledTile::Part k, const std::vector<uint8_t>& v); // à la suite de blob_
    std::shared_ptr<const SpilledTile> store(std::shared_ptr<SpilledTile> out);      // écrit blob_
    void pause(Refusal why, std::string error);

    std::filesystem::path folder_;
    uint64_t limit_ = 0;
    std::shared_ptr<ScratchFile> file_;
    uint64_t room_ = UINT64_MAX, nextCheck_ = 0;
    bool paused_ = false, measured_ = true;
    Refusal refusal_ = Refusal::None;
    std::string error_;
    std::chrono::seconds wait_{1};
    std::chrono::steady_clock::time_point retry_{};
    std::vector<uint8_t> blob_, packed_;
};

// Un bloc LZ4 ; unpack est faux si le bloc est abîmé ou ne fait pas exactement out.size()
void packBlock(std::span<const uint8_t> in, std::vector<uint8_t>& out); // ajoute à out
bool unpackBlock(std::span<const uint8_t> in, std::span<uint8_t> out);

} // namespace img

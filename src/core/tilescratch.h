// Fichier d'échange : les tuiles que seuls d'anciens états d'historique tiennent y attendent quand la mémoire manque (règles de
// PhotoCraft : crates/raster/src/spill.rs, scratch_file.rs et docs/scratch-disks.md).
//
// Un fichier par dossier qui sert, illisible aux autres et effacé du dossier dès sa création : rien ne reste, même après un plantage. Chaque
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

// Les pages entières de ces octets sortent tout de suite de la mémoire du programme, et leur contenu est perdu : seulement ceux que
// plus personne ne lira, d'un bloc que l'on possède. Sans effet hors de Linux
void dropPages(const void* bytes, size_t size);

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
// Où est une tuile, demandé d'un autre fil que celui de l'historique. Vide : elle est là, et y reste tant que ce fil la tient
std::shared_ptr<const SpilledTile> placeOf(const Tile& t);
std::shared_ptr<const SpilledTile> placeOf(const MaskTile& t);

// Les dossiers, dans l'ordre où ils servent, leurs limites et leurs refus. Dans un seul fil à la fois. PhotoCraft ne prend que le
// premier disque coché ; ici un dossier qui refuse laisse la place au suivant, et sert de nouveau dès qu'il le peut
class ScratchStore {
public:
    struct Space {
        uint64_t available = 0, total = 0;
    };
    // nullopt : le système ne le dit pas, la réserve ne compte alors pas. Appelé dans un fil à part
    std::function<std::optional<Space>(const std::filesystem::path&)> space = volumeSpace;
    static std::optional<Space> volumeSpace(const std::filesystem::path& folder);
    // max(1 Gio, 5 % du disque) reste toujours libre
    static uint64_t reserve(const Space& s);
    // Attente d'un dossier qu'on ouvre ou qu'on mesure (PhotoCraft, QUERY_WAIT). Ensuite il ne répond pas : le suivant sert, et sa
    // réponse compte quand elle vient
    std::chrono::milliseconds patience{2000};
    std::atomic<bool> leaving = false; // le programme se ferme : ne plus attendre personne (de n'importe quel fil)

    // limit : taille du fichier de chaque dossier en octets, 0 sans limite. Un nouveau dossier prend un nouveau fichier ; les tuiles
    // des autres y restent
    void configure(const std::vector<std::filesystem::path>& folders, uint64_t limit);
    // nullptr : tous refusent, la tuile reste en mémoire. Un dossier qui a refusé attend 1 s, puis le double, 60 s au plus
    std::shared_ptr<const SpilledTile> put(const Tile& t);
    std::shared_ptr<const SpilledTile> put(const MaskTile& t);
    void trim();
    bool paused() const;                      // aucun dossier ne sert
    std::chrono::milliseconds retryIn() const; // 0 : tout de suite
    enum class Refusal { None, Folder, Silent, Full, Limit, Write };
    // Du premier dossier, quand aucun ne sert
    Refusal refusal() const { return paused() ? places_.front().refusal : Refusal::None; }
    std::string error() const { return paused() ? places_.front().error : std::string(); } // du système, peut être vide
    std::filesystem::path folder() const { return places_.empty() ? std::filesystem::path() : places_.front().folder; }
    const std::shared_ptr<ScratchFile>& file() const { return last_; } // le dernier qui a servi
    uint64_t used() const;                                             // dans les fichiers de tous les dossiers
    bool measured() const { return measured_; }

private:
    struct Answer;
    struct Place {
        std::filesystem::path folder;
        std::shared_ptr<ScratchFile> file;
        uint64_t room = UINT64_MAX, nextCheck = 0;
        bool paused = false;
        Refusal refusal = Refusal::None;
        std::string error;
        std::chrono::seconds wait{1};
        std::chrono::steady_clock::time_point retry{};
        std::shared_ptr<Answer> asked; // question sans réponse
    };
    bool ask(Place& p);
    bool ready(Place& p);
    static void pause(Place& p, Refusal why, std::string error = {});
    void pack(SpilledTile& out, SpilledTile::Part k, const std::vector<uint8_t>& v); // à la suite de blob_
    std::shared_ptr<const SpilledTile> store(const std::function<void(SpilledTile&)>& fill);

    std::vector<Place> places_;
    uint64_t limit_ = 0;
    std::shared_ptr<ScratchFile> last_;
    bool measured_ = true;
    std::vector<uint8_t> blob_, packed_;
};

// Le même disque pour ce qui libère la mémoire et pour l'historique qu'un fichier rend (decodeHistory) : un fil à la fois, chacun son tour
class SharedScratch {
public:
    ScratchStore store; // sous le verrou, sauf leaving
    std::mutex lock;
    std::shared_ptr<const SpilledTile> put(const Tile& t)
    {
        const std::lock_guard held(lock);
        return store.put(t);
    }
};

// Un bloc LZ4 ; unpack est faux si le bloc est abîmé ou ne fait pas exactement out.size()
void packBlock(std::span<const uint8_t> in, std::vector<uint8_t>& out); // ajoute à out
bool unpackBlock(std::span<const uint8_t> in, std::span<uint8_t> out);

} // namespace img

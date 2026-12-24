// Copie de secours d'un document, mise à jour sur place : seules les tuiles changées depuis la copie d'avant s'écrivent
// (PhotoCraft : crates/format/src/autosave.rs et store.rs, un dossier d'objets nommés par leur empreinte ; ici un seul fichier).
//
// Fichier en petit-boutiste :
//   0      « IMAGCOPY », u32 version, zéros
//   4096   première place, 8192 : seconde place, chacune dans un secteur à elle : u64 numéro de la copie, u64 position, u64 taille
//          et u32 crc32 de sa table, puis le crc32 de ces 28 octets
//   12288  morceaux et tables, dans un ordre quelconque
//   table  u32 morceaux, puis pour chacun u64 position, u64 taille, u32 crc32, u8 compressé, 32 octets d'empreinte ;
//          u32 insertions, puis pour chacune u64 position dans le reste, u32 rang du morceau ;
//          u64 taille et octets de la note de l'appelant ; u64 taille et octets du reste
// Le reste et ses morceaux, mis bout à bout, sont un fichier .imagine ordinaire.
//
// Une copie n'écrit que là où la dernière copie complète n'a rien, attend que ce soit sur le disque, puis prend l'autre place :
// arrêtée n'importe où, elle laisse la précédente entière. La place d'une tuile remplacée resert à la copie suivante.
#pragma once

#include "document.h"
#include "filestream.h"

#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <vector>

namespace img {

using PieceHash = std::array<uint8_t, 32>;
using PieceHasher = PieceHash (*)(std::span<const uint8_t>); // sans collision, même cherchée : une empreinte connue ne se réécrit pas

// Le fichier d'une copie, ouvert en lecture et en écriture ; vide : une première copie
struct CopyFile {
    FileSource from;
    FileSink to;
    std::function<bool()> sync; // rend quand tout ce qui est écrit est sur le disque
};
struct CopyStats {
    size_t pieces = 0, written = 0; // morceaux de la copie, et ceux qu'il a fallu écrire
    uint64_t bytes = 0, size = 0;   // octets écrits, taille du fichier
};

bool isCopyFile(const FileSource& file);
// La dernière copie complète, comme un fichier .imagine à donner à decodeDocument ; file doit vivre autant que stream
bool openCopy(const FileSource& file, FileSource& stream, std::vector<uint8_t>* note = nullptr);
// Faux si une écriture est refusée : la copie d'avant est toujours celle que lit openCopy. Le fichier doit être vide ou
// contenir une copie lisible ; sinon rien n'est écrit
bool updateCopy(const Document& doc, std::span<const uint8_t> note, const CopyFile& file, PieceHasher hash, CopyStats* stats = nullptr);

} // namespace img

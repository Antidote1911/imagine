// Format natif d'Imagine (.imagine) : le document avec ses calques, leur position, leurs masques de fusion et
// la sélection.
//
// Fichier en petit-boutiste :
//   « IMAGINE\0 », u32 version, puis des blocs [4 octets de nom][u64 taille][contenu] :
//   HEAD  u32 largeur, u32 hauteur, u32 nombre de calques, i32 calque actif, u32 taille de tuile, u32 bits par couche
//   THMB  (facultatif, juste après HEAD) vignette PNG de l'accueil, 256 px de côté au plus
//   JPGQ  (facultatif) u8 qualité du JPEG d'origine, de 1 à 100
//   META  (facultatif) u32 nombre de paires, puis clé et valeur (u32 longueur et octets UTF-8), dans l'ordre du fichier
//   LAYR  (un par calque, de bas en haut) u32 longueur du nom, nom UTF-8, u8 visible, u8 opacité,
//         4 octets de mode de fusion (clés PSD ou pRef, pGlw, pNeg, pXor, pBrn, pDdg), i32 x, i32 y, u32 nombre de tuiles,
//         puis par tuile : i32 tx, i32 ty, u32 taille compressée, pixels RGBA prémultipliés compressés (zlib)
//         puis u8 verrous (bits de img::Lock), u8 groupe (1 : groupe, 2 : ouvert, 4 : arrière-plan, 8 : écrêté, 16 : cadre), u32 profondeur (0 : niveau
//         supérieur ; les enfants d'un groupe sont les calques juste en dessous, d'une profondeur de plus)
//   COLR  (avant les calques, si le document n'est pas en RVB 8 bits sans profil) u8 mode, u8 profondeur (color.h), profil
//         ICC (u32 taille, octets), palette (u32 entrées + 1, RVB, i32 entrée transparente), encres de bichromie
//   LNAT  (après le LAYR d'un calque de ce document) u32 nombre de tuiles, puis par tuile : i32 tx, i32 ty, u32 taille,
//         valeurs exactes compressées (par couche et par octet, en écarts sur la ligne)
//   LVID  (après le LAYR d'un calque vidéo) f64 images par seconde, u8 drapeaux (1 : vidéo altérée montrée, 2 : métrage
//         gardé), chemin du métrage, u32 tuiles distinctes (u32 taille et pixels compressés, puis, si le document a un
//         COLR autre que RVB 8 bits, u32 taille et valeurs exactes comme LNAT), u32 images distinctes (i32 x, i32 y,
//         u32 tuiles, puis i32 tx, i32 ty, u32 rang de la tuile), u32 images et le rang de chacune, puis celles du métrage
//   TIML  (si le document a un montage) f64 images par seconde, u32 durée, tête de lecture, début et fin de la zone de travail
//   LMSK  (après le LAYR d'un calque qui a un masque de fusion) u8 valeur hors masque, u8 activé, u8 lié,
//         i32 x, i32 y, u32 nombre de tuiles, puis par tuile : i32 tx, i32 ty, u32 taille, gris zlib (256 × 256)
//   LMNT, LSFN, ACNT  (document 16 ou 32 bits, après le LMSK, le LSFM ou l'ACHN) valeurs exactes du masque, du masque
//         filtrant ou de la couche alpha, comme LNAT ; la valeur des pixels absents reste celle du bloc qui précède
//   LSTY  (après le LAYR d'un calque qui a un style de calque) le style (effects.h, encodeStyle)
//   LSMO  (après le LAYR d'un objet dynamique) u64 identifiant du contenu, nom du fichier du contenu, chemin lié
//         (u32 longueur + UTF-8 chacun), u8 rééchantillonnage, u8 mode d'empilement (0 : sans), i32 × 2 origine,
//         u32 étapes du placement (u8 0 : homographie, 9 f64 ; u8 1 : déformation), puis u8 1 si le contenu a déjà
//         été écrit pour une occurrence précédente, sinon 0, u64 taille et le contenu (un fichier Imagine complet),
//         puis i64 date du fichier lié à sa dernière lecture (ms)
//   LSWC  (après le LSMO d'un objet dont une déformation a des points d'angle) u32 rang de l'étape, u32 nombre, puis les
//         nœuds (u, v) de chaque point, 2 f64 ; sans ce bloc, tous les points sont lisses
//   LGHT  (éclairage global, s'il n'est pas celui par défaut) f32 angle, f32 altitude
//   ACHN  (une couche alpha par bloc, dans l'ordre du panneau Couches) u32 longueur, nom UTF-8, u8×3 couleur,
//         u8 opacité (%), u8 drapeaux (1 zones sélectionnées, 2 visible), u8 valeur hors tuiles, u32 tuiles,
//         puis (i32 x, i32 y, gris compressé) par tuile
//   SELE  (si une sélection existe) u32 nombre de tuiles, puis par tuile : i32 tx, i32 ty, u32 taille, masque zlib
//   END
//   HIST  (version 9, après END : illisible ou coupé, il n'empêche pas de lire le document) l'historique, s'il est enregistré avec
//         le document : tuiles et gros morceaux, chacun une seule fois, puis une table qui les situe et décrit les états, puis
//         32 octets : u64 position de la table dans le bloc, u64 taille, u32 crc32, u32 version de la table, « IMAGHIST ». Une
//         tuile que le document tient aussi est désignée par sa place chez lui. Chaque état est un document comme les autres,
//         dont chaque tuile, calque ou contenu d'objet dynamique est un rang dans la table (writeHistory)
// Un bloc de nom inconnu est ignoré à la lecture : une version plus récente peut en ajouter.
#pragma once

#include "document.h"
#include "filestream.h"
#include "storedhistory.h"

#include <cstdint>
#include <functional>
#include <span>
#include <optional>
#include <string>
#include <vector>

namespace img {

constexpr int kMaxDocumentSide = 300000; // comme le format PSB

// Même tracé que dans le fichier Imagine, par exemple pour une forme de flou enregistrée dans une action.
std::vector<uint8_t> encodePath(const Path& path);
std::optional<Path> decodePath(std::span<const uint8_t> bytes);

// Vide si le fichier du document pourra se relire ; sinon pourquoi pas (texte pour l'utilisateur), à demander avant d'écrire
std::string unreadableLayer(const Document& doc);
std::vector<uint8_t> encodeDocument(const Document& doc, std::span<const uint8_t> thumbnailPng = {});
// Les mêmes octets, écrits au fur et à mesure ; faux si le puits a refusé
bool encodeDocument(const Document& doc, const FileSink& sink, std::span<const uint8_t> thumbnailPng = {});
// Avec son historique, sans dépasser limit octets pour lui : la source, puis les instantanés, puis les états d'après leur distance
// au courant, tant qu'il y a la place. L'état courant y est toujours
struct HistorySaved {
    int states = 0, left = 0;             // états écrits, états laissés
    int snapshots = 0, snapshotsLeft = 0; // de même pour les instantanés
    int unreadable = 0;                   // laissés parce que le disque de travail ne les rend pas
    uint64_t bytes = 0;                   // du bloc HIST
};
bool encodeDocument(const Document& doc, const StoredHistory& history, uint64_t limit, const FileSink& sink, std::span<const uint8_t> thumbnailPng = {},
                    HistorySaved* saved = nullptr);
// Les mêmes octets que sans historique, en deux parts (copies de secours, copyfile.h) : les gros morceaux, dont chaque tuile, sont donnés à store
// l'un après l'autre, avant d'être compressés si deflate ; il rend la taille du morceau rangé, ou rien pour refuser. Le reste
// va dans rest, et cuts dit où chaque morceau s'y insère
using StorePiece = std::function<std::optional<uint64_t>(std::span<const uint8_t> raw, bool deflate)>;
struct PieceCut {
    uint64_t at = 0, stored = 0; // octets de rest avant ce morceau ; octets rangés jusqu'à lui compris
};
bool encodeDocument(const Document& doc, const StorePiece& store, std::vector<uint8_t>& rest, std::vector<PieceCut>& cuts);
std::vector<uint8_t> deflatePiece(std::span<const uint8_t> raw); // comme le fait encodeDocument
// Renvoie false et remplit error (texte pour l'utilisateur) si les données ne sont pas un document valide.
bool decodeDocument(const uint8_t* data, size_t size, Document& doc, std::string& error);
// De même, sans garder le fichier en mémoire. copy : une copie de secours, qui tient ce que tenait le programme, donc aussi plus de
// groupes l'un dans l'autre que n'en garde un enregistrement
bool decodeDocument(const FileSource& source, Document& doc, std::string& error, bool copy = false);

// Où est l'historique d'un fichier, sans lire le document ; rien s'il n'en a pas. size nulle : il devrait y être
struct HistoryPlace {
    uint64_t at = 0, size = 0;
};
std::optional<HistoryPlace> findHistory(const FileSource& source);
// opened : le document que decodeDocument vient de rendre de ce fichier, sans modification ; ses tuiles et les identifiants de ses
// calques servent aux états. room : la mémoire que l'historique peut prendre ; au-delà, les tuiles des états les plus éloignés vont
// dans scratch. Faux et error : abîmé, ou trop grand
class SharedScratch; // tilescratch.h
bool decodeHistory(const FileSource& source, const HistoryPlace& place, const Document& opened, StoredHistory& history, uint64_t room, std::string& error,
                   SharedScratch* scratch = nullptr);

} // namespace img

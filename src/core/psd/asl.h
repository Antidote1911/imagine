// Bibliothèques de styles de calque de Photoshop (.asl : panneau Styles › Importer des styles… / Exporter des
// styles…), d'après PhotoCraft (craft-psd asl.rs pour le conteneur, photocraft-io asl_map.rs pour la
// correspondance, engine-core style_asl_cmds.rs pour le nom du groupe).
//
// Fichier, version 2.3 :
//   u16 2, « 8BSL », u16 3, u32 longueur des motifs, motifs (enregistrements du bloc Patt),
//   u32 nombre de styles, puis chaque style : u32 longueur, descripteur versionné d'identité (classe null :
//   « Nm  » nom, « Idnt » identifiant), descripteur versionné du style (classe Styl : documentMode, Lefx, le même
//   arbre que le bloc lfx2 d'un calque, et blendOptions s'il y a lieu : Md, Opct, fillOpacity), zéros de bourrage.
// À la lecture, le bourrage (trois octets au plus) est sauté que la longueur l'ait compté ou non ; à l'écriture, il
// est compté.
#pragma once

#include "psdstyle.h"

#include "../stylepresets.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace img::psd {

// Styles lus d'un même fichier, au plus (PhotoCraft)
constexpr size_t kMaxAslStyles = 10000;

struct AslRead {
    // Les styles du fichier, dans son ordre. Noms uniques dans le fichier (sans tenir compte de la casse) : un nom
    // vide devient « Style N » (N : rang dans le fichier), un nom répété « Nom 2 », « Nom 3 »…
    StyleGroup group;
    std::vector<NamedPattern> patterns; // motifs du fichier (incrustations de motif, contours en motif, textures)
    std::vector<std::string> warnings;  // ce qui est laissé de côté, pour l'utilisateur
    std::string error;                  // non vide : le fichier ne se lit pas, et le reste est vide
};

struct AslWrite {
    Bytes bytes;
    std::vector<std::string> warnings;
    std::string error; // non vide : rien n'est écrit
};

// Nom du groupe qui reçoit les styles d'un fichier : groupName (en général le nom du fichier sans extension), ou
// « Styles importés » s'il est vide ; le nom d'un groupe prédéfini devient « Nom 2 » (on ne remplace jamais un groupe
// prédéfini). Un groupe de l'utilisateur de même nom est remplacé par l'appelant (PhotoCraft).
std::string aslGroupName(std::string_view groupName);

// Lit une bibliothèque de styles. Un fichier tronqué, d'une autre signature ou version, ou sans aucun style est une
// erreur. Ce qu'imagine ne garde pas (effet inconnu, option de fusion avancée, échelle des effets autre que 100 %)
// est laissé de côté avec un avertissement qui nomme le style ; les motifs absents du fichier sont signalés.
AslRead readAsl(View bytes, std::string_view groupName);

// Écrit les styles et les motifs que leurs effets utilisent. Les options de fusion ne sont écrites que si le style en
// porte une. Chaque style reçoit un identifiant stable en forme d'UUID.
AslWrite writeAsl(std::span<const StylePreset> styles);

// Identifiant d'un style écrit : FNV-1a 128 bits du nom et du rang (PhotoCraft)
std::string aslStyleId(size_t index, std::string_view name);

} // namespace img::psd

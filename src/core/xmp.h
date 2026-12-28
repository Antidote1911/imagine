// Paquet XMP d'un document (Fichier › Informations) : les champs d'Élémentaire se lisent et se réécrivent dans le paquet
// du fichier, dont toutes les autres propriétés restent telles quelles, caractère pour caractère (règles de PhotoCraft,
// engine-core/src/cmd/file_cmds/info.rs).
#pragma once

#include "document.h"
#include "exif.h"

#include <optional>
#include <string>
#include <string_view>

namespace img {

// Les champs d'Élémentaire. De plusieurs langues, la première ; de plusieurs auteurs ou mots-clés, tous, séparés par « ; »
Document::FileInfo readFileInfo(const std::string& xmp);
// Le paquet avec ces champs : seuls ceux qui ont changé sont ôtés de leur place et écrits dans une description à part.
// Un paquet vide ou sans élément RDF est remplacé par un paquet neuf
std::string writeFileInfo(const std::string& xmp, const Document::FileInfo& info);
// Ce que montre Données brutes : le paquet que donnerait OK, ou le paquet illisible tel quel tant que rien n'a changé
std::string fileInfoPreview(const std::string& xmp, const Document::FileInfo& info);
// Le paquet à enregistrer avec le document : à l'endroit et à sa résolution. Vide sans paquet ni information
std::string documentXmp(const Document& doc);
// Le paquet d'un nouveau document : logiciel, dates (toutes égales à now, ISO 8601), format, mode RVB et profil
std::string startingXmp(const Document& doc, const std::string& creator, const std::string& now);
// Le paquet (un neuf s'il est vide) avec cet élément rdf:Description de plus ; un paquet sans élément RDF reste tel quel
std::string xmpWithDescription(std::string xmp, const std::string& description);
std::string xmpEscaped(std::string_view text);
// Le paquet présenté : de <x:xmpmeta> à </x:xmpmeta>, un élément par ligne, en retrait selon sa profondeur. Un paquet mal
// formé, ou dont un saut de ligne changerait une valeur, est rendu tel quel
std::string xmpText(const std::string& packet);
// Le paquet sans les propriétés qui ne décrivent que le document à calques (DocumentAncestors, TextLayers) : elles
// suffisent à dépasser un segment JPEG
std::string flatXmp(std::string xmp);
// Une propriété simple : premier rdf:li d'une liste, texte d'un élément ou attribut. Jamais vide
std::optional<std::string> xmpValue(const std::string& xmp, std::string_view property);
// tiff:XResolution, tiff:YResolution et tiff:ResolutionUnit
Density xmpDensity(const std::string& xmp);

} // namespace img

// Paquet XMP d'un document (Fichier › Informations) : les champs d'Élémentaire se lisent et se réécrivent dans le paquet
// du fichier, dont toutes les autres propriétés restent telles quelles, caractère pour caractère (règles de PhotoCraft,
// engine-core/src/cmd/file_cmds/info.rs).
#pragma once

#include "document.h"
#include "exif.h"

#include <functional>
#include <map>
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
// Les pages Données audio et Données vidéo (PhotoCraft, file_cmds/info/media.rs) : les propriétés XMP Dynamic Media qui se
// modifient, sous le nom que leur donne la boîte. readMediaInfo donne aussi celles qui ne font que se lire
struct MediaField {
    enum Kind { Text, Date, Number, Note, Timecode };
    const char *key, *property;
    Kind kind = Text;
};
inline constexpr MediaField kMediaFields[] = {
    {"artist", "artist"}, {"album", "album"}, {"genre", "genre"}, {"composer", "composer"}, {"engineer", "engineer"}, {"releaseDate", "releaseDate", MediaField::Date},
    {"comments", "comment"}, {"numberOfBeats", "numberOfBeats", MediaField::Number}, {"tempo", "tempo", MediaField::Number}, {"rootNote", "key", MediaField::Note},
    {"instrument", "instrument"}, {"tapeName", "tapeName"}, {"scene", "scene"}, {"shotTake", "shotName"}, {"shotDate", "shotDate", MediaField::Date},
    {"logComment", "logComment"}, {"alternateTapeName", "altTapeName"}, {"alternateTimecode", "altTimecode", MediaField::Timecode}};
using MediaInfo = std::map<std::string, std::string, std::less<>>;
MediaInfo readMediaInfo(const std::string& xmp);
// Le paquet avec ces valeurs, le reste caractère pour caractère. Rien si une valeur est refusée : refused dit laquelle, « xmp »
// pour un paquet illisible
std::optional<std::string> writeMediaInfo(const std::string& xmp, const MediaInfo& edits, std::string& refused);
// Une date XMP : l'année, le mois, le jour, ou le jour et l'heure ; « / » et l'espace y valent « - » et « T ». Rien si elle est fausse
std::optional<std::string> mediaDate(std::string_view typed);
bool validXmpText(std::string_view text); // sans caractère interdit en XML
// Le paquet à enregistrer avec le document : à l'endroit et à sa résolution. Vide sans paquet ni information
std::string documentXmp(const Document& doc);
bool xmpReplaced(const Document& doc); // le paquet d'origine, mal formé, laisse-t-il la place à un neuf ?
// Le paquet d'un nouveau document : logiciel, dates (toutes égales à now, ISO 8601), format, mode RVB et profil
std::string startingXmp(const Document& doc, const std::string& creator, const std::string& now);
// Le paquet (un neuf s'il est vide) avec cet élément rdf:Description de plus ; un paquet sans élément RDF reste tel quel
std::string xmpWithDescription(std::string xmp, const std::string& description);
// Le paquet avec cet historique de Photoshop (photoshop:History) à la place du sien ; un paquet mal formé reste tel quel
std::string xmpWithHistory(const std::string& xmp, std::string_view history);
std::string xmpEscaped(std::string_view text);
// Le paquet présenté : de <x:xmpmeta> à </x:xmpmeta>, un élément par ligne, en retrait selon sa profondeur. Un paquet mal
// formé, ou dont un saut de ligne changerait une valeur, est rendu tel quel
std::string xmpText(const std::string& packet);
// Le paquet sans les propriétés qui ne décrivent que le document à calques (DocumentAncestors, TextLayers) : elles
// suffisent à dépasser un segment JPEG
std::string flatXmp(std::string xmp);
// Le paquet sans les propriétés, éléments ou attributs, que drop désigne par leur nom qualifié ; vide s'il est mal formé
std::string xmpWithout(std::string_view xmp, const std::function<bool(std::string_view)>& drop);
// Les métadonnées qu'un fichier exporté garde (Camera Raw, Enregistrer les images) ; noPlace : sans aucune information de lieu
enum class KeptMetadata { Copyright, CopyrightAndContact, AllButDevelop, AllButCameraAndDevelop, All };
void keepMetadata(Document& doc, KeptMetadata kept, bool noPlace);
// Une propriété simple : premier rdf:li d'une liste, texte d'un élément ou attribut. Jamais vide
std::optional<std::string> xmpValue(const std::string& xmp, std::string_view property);
// tiff:XResolution, tiff:YResolution et tiff:ResolutionUnit
Density xmpDensity(const std::string& xmp);

} // namespace img

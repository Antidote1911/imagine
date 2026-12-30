#pragma once

#include "psd.h"
#include "psddata.h"
#include "psdstyle.h"

#include "../puppet.h"
#include "../smartobject.h"

#include <map>
#include <set>
#include <unordered_map>

// Interne à la lecture et à l'écriture des PSD : ce que se partagent les fichiers de correspondance.
namespace img::psd {

struct EngineValue;
struct TextState;
struct SmartState;

// Les octets de l'image fusionnée d'origine et ce qu'elle montre. Les tuiles restent partagées avec le
// document et son historique, même lorsqu'on annule une modification (#24316).
struct MergedSource {
    Header header;
    uint16_t compression;
    bool alpha;
    Bytes data;
    DocumentColor color;
    GlobalLight light;
    std::vector<Layer> layers;
    std::vector<AlphaChannel> channels;
};

// Plusieurs placements peuvent partager le contenu et la provenance d'un même identifiant.
struct LinkedFile {
    std::string name;
    SmartSource source = SmartSource::None;
    std::shared_ptr<const Document> contents;
    uint64_t id = newContentsId();
};

struct Import {
    const File& file;
    Document& doc;
    Context ctx;
    const PsdReadOptions& options;
    std::vector<std::string>& warnings;
    uint64_t budget = 0; // ce qui reste pour les contenus incorporés
    std::shared_ptr<const EngineValue> txt2; // bloc Txt2, lu au premier texte
    bool txt2Read = false;
    std::map<std::string, LinkedFile> contents; // déjà lus

    void warn(const std::string& s) { warnings.push_back(s); }
};

struct Export {
    const Document& doc;
    const PsdWriteOptions& options;
    Context ctx;
    std::vector<std::string>& warnings;
    File file;
    std::unordered_map<uint64_t, uint32_t> ids; // uid d'un calque → son numéro dans le PSD
    uint32_t nextId = 0;
    std::vector<Block> globals; // blocs globaux à écrire
    bool freshComps = false;
    bool dropTimeline = false;
    std::shared_ptr<TextState> texts; // psdtext.cpp
    std::shared_ptr<SmartState> smart; // psdsmart.cpp
    const Document* shown = nullptr;   // le document dont l'image fusionnée est faite, s'il n'est pas celui des calques

    void warn(const std::string& s) { warnings.push_back(s); }
};

// psdfilters.cpp : les mêmes réglages dans un évènement d'action (atn.cpp). classe : celle du filtre (« GsnB »)
struct FilterCommand {
    std::string command;
    std::vector<std::string> values;
    bool dialog = false; // la commande a une boîte
};
std::optional<FilterCommand> filterCommand(std::string_view classId, const Descriptor& d);
// Un effet de la Galerie de filtres, enregistré sous son propre nom (« plaster ») ou par la galerie (GEfc) ; il prend les
// couleurs du moment (kGalleryColors dans ses valeurs)
std::optional<FilterCommand> galleryCommand(const std::string& id, const Descriptor& d);
inline constexpr const char* kGalleryColors = "x:gallery=colors";
struct FilterEvent {
    std::string classId, name;
    std::optional<Descriptor> descriptor; // rien : filtre sans réglage
};
std::optional<FilterEvent> filterEvent(const std::string& command, const std::vector<std::string>& values);
// Niveaux enregistré par le bouton Auto : un indicateur dans l'entrée composite, sans valeurs. Rien : des valeurs ordinaires ;
// commande nulle : un calcul inconnu, l'élément se garde tel quel (PhotoCraft #28028, #28029). stored : l'écriture d'un filtre
// dynamique, où une clé inconnue compte aussi
struct AutoLevelsEntry {
    const char* command = nullptr;
};
std::optional<AutoLevelsEntry> autoLevelsEntry(const Descriptor& d, bool stored);
// Niveaux, Courbes et Teinte/Saturation
std::optional<Adjustment> toneAdjustment(const Descriptor& d);
std::optional<Descriptor> toneDescriptor(const Adjustment& a);

// « Calque « nom » : message »
std::string layerNote(const std::string& layer, const std::string& message);

// Cadres de PhotoCraft, bloc pcFr du groupe extérieur. La forme reste aussi dans
// un masque vectoriel de groupe, pour les lecteurs qui ignorent ces données.
struct FrameInfo {
    Path path;
    bool inverted = false;
    std::optional<ShapeStroke> stroke;
};
Bytes writeFrame(const Layer& layer);
std::optional<FrameInfo> readFrame(View data);

// Photoshop place le cadre, son masque et son contour sur un seul groupe.
std::optional<Descriptor> readPhotoshopFrame(View data);
// Rien si le cadre ne convient pas, tableau vide si le bloc existant est encore valable.
std::optional<Bytes> writePhotoshopFrame(const Layer& layer, const Context& ctx);

// psdextra.cpp : ressources et blocs du document entier
void readDocumentExtras(Import& in); // profil, résolution, repères, tracés, notes, comptage, échelle, éclairage
void readLayerExtras(Import& in); // ce qui renvoie aux calques : compositions, tranches
std::vector<std::string> channelNames(const File& f);
bool mergedHasAlpha(const File& f);
std::optional<Artboard> readArtboard(View data, const Context& c);
Bytes writeArtboard(const Artboard& a, const std::vector<Guide>& guides);
// Ce que les ressources disent de l'image fusionnée
struct MergedInfo {
    bool alpha = false; // elle a une couche de transparence
    bool real = true;   // elle montre vraiment l'image (compatibilité maximale)
    std::vector<const AlphaChannel*> extra;
    int quickMask = -1; // rang de la couche du mode Masque dans le fichier
    Bytes links;        // ressource 1026 : groupe de liens de chaque enregistrement
};
void writeDocumentExtras(Export& out, const MergedInfo& merged); // ressources d'après le document et celles gardées
bool compsChanged(const Document& doc);
void readTimeline(Import& in); // Montage (ressource 1075), une fois les calques lus
bool timelineDeleted(const Document& doc); // le montage du fichier a été supprimé
std::optional<Bytes> withoutTimeline(View shmd); // shmd sans les données de montage ; vide : pas de bloc ; rien : inchangé
// shmd d'un calque avec ses réglages de compositions ; vide : pas de bloc
Bytes layerCompsBlock(const Export& out, const Layer& l, uint32_t id, const Block* shmd);
std::shared_ptr<const Duotone> readDuotone(const File& f, const CmykSpace* cmyk, bool& unknown);
Bytes writeDuotone(const Document& doc);
Bytes hdrToning(); // psdexport.cpp

// psdtext.cpp
std::shared_ptr<const TextContent> readText(Import& in, View tysh, const std::string& layer);
// Met à jour les blocs du calque de texte l (TySh) ; faux : écrit comme des pixels
bool writeText(Export& out, const Layer& l, std::vector<Block>& raw);
void finishText(Export& out); // bloc Txt2 du document
// limites de la césure d'un document d'avant elles, reprises de ses données PSD ; settled : les textes déjà enregistrés avec elles
// (1 : avec le Tsume et le Cylindre, repris de même)
void restoreHyphenation(Document& doc, const std::map<size_t, int>& settled);

// Remplace le bloc key, ou l'ajoute à la fin
void putBlock(std::vector<Block>& blocks, std::string_view key, Bytes data);

// psdsmart.cpp
// L'objet dynamique du calque l (ses pixels, déjà lus, reçoivent le masque filtrant) ; rien : il reste des pixels
std::shared_ptr<const SmartObject> readSmart(Import& in, const LayerRecord& rec, Layer& l, SmartSource& source);
bool writeSmart(Export& out, const Layer& l, std::vector<Block>& raw);
// La méthode avec laquelle un objet dynamique est dessiné, que Photoshop n'enregistre pas : un bloc privé, celui de PhotoCraft
// (#28339). sm nul : le calque n'est pas un objet dynamique, le bloc est retiré
inline constexpr const char* kMethodKey = "pcIm";
void writeMethod(const SmartObject* sm, std::vector<Block>& raw);
void finishSmart(Export& out); // contenus incorporés
// Les pixels d'un objet dont les filtres passent par un masque : le fichier garde le résultat sans le masque
const TileBuffer* smartPixels(const Export& out, const Layer& l, int& x, int& y);
// Mémoire que demanderont les pixels d'un PSD
uint64_t pixelsNeeded(View data); // psdimport.cpp

// psdfilters.cpp : filtres dynamiques
// Réglages d'une dispersion dont il faut choisir la carte, sans ouvrir de chemin issu du fichier.
std::optional<Displacement> pendingDisplacement(const SmartFilter& f);
// Une galerie liée reste opaque tant que l’utilisateur n’a pas choisi
// toutes ses textures. Seuls les noms de fichiers servent à l’affichage.
struct PendingGallery {
    std::vector<std::string> fields;
    std::vector<std::pair<size_t, std::string>> textures;
};
std::optional<PendingGallery> pendingGallery(const SmartFilter& f);
SmartFilter filterFromItem(const Descriptor& item);
std::optional<Descriptor> filterToItem(const SmartFilter& f); // rien : ce filtre ne s'écrit pas en PSD
// Le maillage que Photoshop a résolu pour une Déformation de la marionnette lue dans un PSD ; rien : pas de maillage, ou il ne
// vaut plus pour ces épingles
struct PuppetMeshData {
    PuppetMesh mesh;
    std::vector<std::array<double, 2>> deformed;
};
std::shared_ptr<const PuppetMeshData> storedPuppetMesh(const SmartFilter& f);
// Le maillage a été bâti pour ces coins de l'objet (x, y à la suite). Sinon ses épingles sont résolues ici
void keepPuppetMesh(SmartFilter& f, const std::optional<std::array<double, 8>>& corners);

} // namespace img::psd

// Ce qu'un document garde du fichier PSD dont il vient : les blocs et ressources qu'imagine ne comprend pas, ou dont
// il ne montre qu'une partie. Réécrits tels quels tant que ce qu'ils décrivent n'a pas changé (PhotoCraft).
#pragma once

#include "psdfile.h"

namespace img {
class Document;
struct Layer;
struct LinkedFileStamp;
struct SmartObject;
}

namespace img::psd {

// Un objet dont on n'a que le rendu garde son type et ses blocs tant que ses pixels sont intacts.
enum class SmartSource { None, Embedded, Linked, Library };
bool originalPixels(const Layer& layer);
bool originalSmart(const Layer& layer);
SmartSource cachedSmartSource(const Layer& layer);
// Source choisie par l'utilisateur pour le calque actif et ses autres occurrences encore intactes.
bool relinkCachedObjects(Document& doc, std::shared_ptr<const Document> contents, const std::string& path, const std::string& name, LinkedFileStamp stamp);

struct LayerData {
    uint32_t id = 0;
    std::vector<Block> blocks;
    Bytes ranges; // fusion conditionnelle : les couches au-delà de Gris, Rouge, Vert, Bleu
    // Les pixels du calque tels que lus : image d'un texte, d'un objet ou d'une forme que nous ne savons pas refaire.
    // Tant qu'ils n'ont pas bougé, les blocs d'origine restent vrais.
    bool frozen = false;
    bool live = false; // lu comme un texte ou un objet dynamique que nous savons refaire : pixellisé, ses blocs ne valent plus
    uint64_t revision = 0;
    int x = 0, y = 0;
    Rect rect; // le cadre du calque tel que lu, marges vides comprises
    SmartSource source = SmartSource::None;
    std::shared_ptr<const SmartObject> smart; // l'objet dynamique tel que lu
    bool operator==(const LayerData&) const = default;
};

std::string keptAdjustment(const Layer& layer); // la clé du réglage que nous ne savons pas lire, gardé tel quel et sans effet ; vide : aucun
std::string artboardPreset(const LayerData& data); // la taille prédéfinie que dit le bloc du plan de travail ; vide : aucune

struct MergedSource;

struct DocumentData {
    std::vector<Resource> resources;
    std::vector<Block> blocks;
    std::string xmp; // métadonnées d'origine
    std::shared_ptr<const MergedSource> merged; // image fusionnée du fichier ouvert, hors du format .imagine
    bool operator==(const DocumentData&) const = default;
};

} // namespace img::psd

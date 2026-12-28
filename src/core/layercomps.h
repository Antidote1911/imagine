// Panneau Compositions de calques (Fenêtre › Compositions de calques) : règles de PhotoCraft
// (crates/doc/src/comps.rs, crates/engine-vector/src/cmd/comps_cmds.rs). Une composition retient, pour chaque
// calque, sa visibilité, sa position (le coin haut gauche de son contenu, ou de son plan de travail) et son
// apparence (mode de fusion, opacité, fond, style de calque) ; trois options choisissent ce qu'elle rétablit.
#pragma once

#include "blend.h"

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace img {

class Document;
struct Layer;
struct LayerStyle;

struct CompAppearance {
    BlendMode blend = BlendMode::Normal;
    uint8_t opacity = 255, fillOpacity = 255;
    std::shared_ptr<const LayerStyle> style;
    bool operator==(const CompAppearance& o) const;
};

// L'état d'un calque retenu par une composition ; nullopt : pas retenu
struct CompLayerState {
    uint64_t layer = 0; // uid du calque
    std::optional<bool> visible;
    std::optional<std::pair<int, int>> position;
    std::optional<CompAppearance> appearance;
    bool operator==(const CompLayerState&) const = default;
};

struct LayerComp {
    uint32_t id = 0; // jamais 0 (0 : le dernier état du document)
    std::string name, comment;
    bool visibility = true, position = true, appearance = true; // Appliquer aux calques : Visibilité, Position, Apparence
    std::vector<CompLayerState> states;
    const CompLayerState* state(uint64_t uid) const;
    bool operator==(const LayerComp&) const = default;
};

struct LayerComps {
    std::vector<LayerComp> list;          // dans l'ordre du panneau
    uint32_t lastApplied = 0;             // la composition appliquée en dernier (0 : aucune)
    std::optional<LayerComp> lastState;   // « Dernier état du document », pris avant la première application
    const LayerComp* find(uint32_t id) const;
    LayerComp* find(uint32_t id);
    // Les calques tels que la dernière application les a laissés, le temps de la session : tant qu'ils n'ont pas changé, le
    // dernier état du document reste celui d'avant (PhotoCraft #18786). Ni enregistré, ni comparé
    std::vector<CompLayerState> left;
    // La composition d'où vient la disposition des calques, quand une copie a pris la marque sans être appliquée (0 : aucune) ;
    // rien tant que c'est lastApplied (PhotoCraft #18786). Ni comparée, ni enregistrée : voir markedForFile()
    std::optional<uint32_t> layout;
    int indexOf(uint32_t id) const;
    bool operator==(const LayerComps& o) const { return list == o.list && lastApplied == o.lastApplied && lastState == o.lastState; }
};

// La position retenue d'un calque : le coin haut gauche de son contenu (de son plan), rien pour un calque de
// réglage ou de remplissage, un groupe ordinaire ou un calque vide
std::optional<std::pair<int, int>> compPosition(const Layer& l);
std::vector<CompLayerState> captureStates(const Document& doc);

// Nouvelle composition de calques : l'état de tous les calques ; elle devient la composition appliquée
uint32_t newLayerComp(Document& doc, std::string name, std::string comment, bool visibility, bool position, bool appearance);
// « Composition de calques n » : le premier numéro libre (base traduite par l'appelant)
std::string nextLayerCompName(const Document& doc, const std::string& base);
// Rétablit ce que la composition retient (seulement ses options, ou tout avec all). Une composition qui retient la visibilité
// masque les calques ajoutés depuis sa capture ; all (le dernier état du document) les laisse (PhotoCraft #18786)
void applyCompStates(Document& doc, const LayerComp& comp, bool all);
// Appliquer la composition : garde d'abord le dernier état du document si la disposition a changé depuis
bool applyLayerComp(Document& doc, uint32_t id);
// Appliquer la composition précédente (delta -1) ou suivante (+1), en boucle
bool stepLayerComp(Document& doc, int delta);
bool restoreLastDocumentState(Document& doc);
// Mettre à jour : what 0 tout, 1 la visibilité, 2 la position, 3 l'apparence
bool updateLayerComp(Document& doc, uint32_t id, int what);
bool deleteLayerComp(Document& doc, uint32_t id);
uint32_t duplicateLayerComp(Document& doc, uint32_t id, const std::string& copySuffix);
// Les calques retenus qui n'existent plus (le triangle d'avertissement de Photoshop)
// La composition que le fichier donne comme appliquée : celle d'où viennent les calques, pas une copie jamais appliquée qui en
// diffère (0 : aucune)
uint32_t markedForFile(const Document& doc);
int missingLayers(const Document& doc, const LayerComp& comp);
// Effacer l'avertissement : oublie les calques supprimés (d'une composition, ou de toutes avec id 0)
bool clearCompWarnings(Document& doc, uint32_t id);

// Fichier › Exportation › Compositions de calques vers fichiers… : « <préfixe>_<rang>_<nom>[_<commentaire>].<ext> »,
// rang sur 4 chiffres depuis 0000 (sans rang si index < 0) ; spaceToDash : espaces en « - » (PNG) ; caractères
// interdits en « _ » ; au plus 255 octets, le commentaire raccourci d'abord, puis le nom, puis le préfixe
std::string compFileName(const std::string& prefix, int index, const std::string& name, const std::string& comment, const std::string& ext,
                         bool spaceToDash);

} // namespace img

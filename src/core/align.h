// Calque › Alignement et Calque › Répartition, et les boutons de l'outil Déplacement : règles de Photoshop, telles
// que PhotoCraft les a mesurées (crates/engine-core/src/cmd/layer_multi_cmds/align.rs)
#pragma once

#include "types.h"

#include <string>
#include <vector>

namespace img {

class Document;

// 0 bords supérieurs, 1 centres dans le sens vertical, 2 bords inférieurs, 3 bords gauches, 4 centres dans le sens
// horizontal, 5 bords droits
enum class AlignEdge { Top, VCenter, Bottom, Left, HCenter, Right };

struct AlignResult {
    bool ok = false;
    std::string error; // refus, à montrer (calque verrouillé, rien à aligner)
    int moved = 0;
};

// Aligne les calques choisis et ceux qui leur sont liés : sur la sélection s'il y en a une (quel que soit le nombre de
// calques), sinon sur son plan de travail pour un seul calque, sinon sur le rectangle qui contient tous les calques
// toCanvas : toujours sur la zone de travail, les calques liés suivant le leur (PhotoCraft #10337)
bool canAlignLayers(const Document& doc, const std::vector<int>& layers, bool toCanvas = false); // pour le menu
AlignResult alignLayers(Document& doc, const std::vector<int>& layers, AlignEdge edge, bool toCanvas = false);
// Les calques liés qui participent à la répartition comptent aussi pour le menu.
bool canDistributeLayers(const Document& doc, const std::vector<int>& layers);
// Répartit trois calques ou plus : kind 0 à 5 comme AlignEdge, 6 Horizontalement, 7 Verticalement (espaces égaux)
AlignResult distributeLayers(Document& doc, const std::vector<int>& layers, int kind);

} // namespace img

#pragma once

#include "enginedata.h"

#include "../textlayer.h"

namespace img::psd {

// Texte sur un tracé dans les cadres du bloc Txt2 (PhotoCraft crates/text/src/psd_path.rs) : EngineData ne le connaît pas.
// Le cadre donne une liste de segments de Bézier (huit nombres chacun), une matrice vers l'espace du texte et la place du
// texte en segments (−1 : par défaut ; un tracé fermé commence à son dernier ancrage).
std::optional<TextShape> readTextPath(const EngineValue& frame);
// L'entrée de la liste des cadres mise à jour. Un cadre qui place déjà le texte ainsi reste tel quel ; sinon le côté et le
// départ d'un tracé fermé passent dans le tracé, faute d'exemple de Photoshop qui les écrive à part.
void writeTextPath(EngineValue& entry, const TextShape& shape);

} // namespace img::psd

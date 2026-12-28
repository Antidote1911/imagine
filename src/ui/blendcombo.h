// Liste des modes de fusion, dans l'ordre et avec les groupes du menu de Photoshop. La même liste sert au
// panneau Calques, à la boîte Remplir et aux barres d'options du pinceau, du pot de peinture et du dégradé.
#pragma once

#include "core/blend.h"

#include <vector>

class QComboBox;
class QString;

// L'icône de la famille d'un mode : un signe pour chacun des groupes que la liste sépare (PhotoCraft #18374)
QString blendGlyph(img::BlendMode mode);

// behind, clear : « Derrière » et « Effacer » après « Fondu », comme dans les listes des outils de peinture et de
// la boîte Remplir de Photoshop (pinceau, pot de peinture, Remplir : les deux ; dégradé : Derrière seulement).
void fillBlendModes(QComboBox* combo, bool behind = false, bool clear = false);
// Grise les modes qu'une cible ne peut pas prendre (comme Photoshop) : sans transparence (arrière-plan, pixels
// transparents verrouillés) « Derrière » et « Effacer » ; sur un masque de fusion, les modes qui demandent de la
// couleur ou de la transparence.
void setPaintModesEnabled(QComboBox* combo, bool transparency, bool colour);
// Grise en plus ces modes, refusés par le format du document (img::greyedModes) ; celui qui était choisi devient Normal
void greyBlendModes(QComboBox* combo, const std::vector<img::BlendMode>& modes);
// Le mode à utiliser vraiment : Normal à la place d'un mode grisé.
img::BlendMode usableMode(img::BlendMode mode, bool transparency, bool colour);
// Groupe : « Passe-transmission » en tête de liste ; sinon retiré. Pour une liste déjà remplie.
void setPassThroughOffered(QComboBox* combo, bool offered);
img::BlendMode blendModeOf(const QComboBox* combo);
// La ligne d'une touche de mode : `step` 1 ou -1, la ligne active suivante ou précédente, en boucle ; 0, celle de `mode`. Les
// séparateurs, les modes grisés et les lignes qui n'en sont pas un (Remplacer) sont passés. -1 : aucune
int blendRow(const QComboBox* combo, int step, img::BlendMode mode = {});
void selectBlendMode(QComboBox* combo, img::BlendMode mode);

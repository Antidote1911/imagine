// Objets dynamiques (Calque › Objets dynamiques) : un calque dont les pixels sont le rendu d'un document imbriqué,
// son contenu, placé dans le document par une suite de transformations. Le contenu ne change pas quand on
// transforme le calque : chaque transformation est refaite depuis lui, sans perte (modèle de PhotoCraft,
// crates/doc/src/lib.rs SmartObject et crates/engine-core/src/cmd/smart_cmds).
//
// Le contenu est partagé entre les copies du calque (Dupliquer le calque) : modifier le contenu change toutes les
// occurrences qui ont le même contentsId ; Nouvel objet dynamique par Copier en donne un nouveau.
#pragma once

#include "document.h"
#include "perspective.h"
#include "stack.h"
#include "transform.h"
#include "warp.h"

#include <memory>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace img {

uint64_t newContentsId();

struct SmartObject {
    std::shared_ptr<const Document> contents;
    uint64_t contentsId = newContentsId();
    std::string fileName; // nom du contenu (« Calque 1.imagine ») : titre de Modifier le contenu, nom proposé à l'export
    // Objet lié (Importer et lier, Convertir en objet lié) : le fichier dont le contenu est relu ; vide : incorporé
    std::string linkedPath;
    int64_t linkedStamp = 0; // date de modification du fichier lié à sa dernière lecture (ms) : à jour ou modifié
    // Du contenu (son pixel (0, 0) à l'origine) vers le document, dans l'ordre : homographies (une transformation
    // affine en est une) et déformations (coordonnées du document au moment où elles ont été faites)
    std::vector<std::variant<Homography, Warp>> steps;
    // Position du calque au dernier rendu : un déplacement entier du calque (outil Déplacement, recadrage…) décale
    // le placement d'autant sans rien recalculer
    int originX = 0, originY = 0;
    Resample method = Resample::Bicubic;
    std::optional<StackStat> stackMode; // Mode d'empilement : les calques du contenu combinés pixel par pixel
};

// Les pixels du contenu (sa zone de travail, l'origine en (0, 0)), ou leur combinaison par le mode d'empilement ;
// gardés en cache pour les rendus suivants
Layer smartContentsImage(const SmartObject& sm);
// Recalcule les pixels du calque depuis son contenu et son placement (le décalage entier depuis le dernier rendu
// est ajouté au placement)
void renderSmartObject(Layer& l);
// Ajoute une transformation au placement et refait le rendu ; faux si le calque n'est pas un objet dynamique
bool transformSmartObject(Layer& l, const Homography& h);
bool warpSmartObject(Layer& l, const Warp& w);
// Calque › Objets dynamiques › Réinitialiser la transformation : le contenu à 100 %, sans rotation, inclinaison,
// torsion, perspective ni déformation, centré sur le centre des quatre coins de l'objet (règle de PhotoCraft)
bool resetSmartTransform(Layer& l);
// Le placement est-il déjà à 100 % (un simple déplacement) ?
bool smartTransformIsIdentity(const Layer& l);
// L'homographie d'une application affine donnée par l'image de trois points
Homography homographyOf(const Affine& m);

// Calque › Objets dynamiques › Convertir en objet dynamique : les blocs sélectionnés (ou le calque actif) deviennent
// un objet dynamique, à la place du plus haut. Un calque seul garde dans le contenu son masque, son style et son
// fond ; l'objet prend sa visibilité, son opacité, son mode, son écrêtage, sa couleur et ses verrous. L'arrière-plan
// devient « Calque 0 ». Le contenu est recadré sur ce qui est visible. Faux si rien n'est visible (règle de
// PhotoCraft : « le calque est vide »).
bool convertToSmartObject(Document& doc, const std::string& backgroundName = "Calque 0");
// Calque › Objets dynamiques › Convertir en calques : les calques du contenu reviennent dans le document à la place
// de l'objet, au placement de l'objet ; plusieurs calques vont dans un groupe du nom de l'objet. Un placement
// autre qu'un déplacement transforme chaque calque. Rend l'index du calque (ou groupe) obtenu, -1 sinon.
int convertSmartToLayers(Document& doc, int i);
// Le contenu c remplace celui de toutes les occurrences de contentsId (Modifier le contenu puis Enregistrer,
// Remplacer le contenu) ; keepSize : le placement est gardé tel quel (sinon, un nouveau contenu d'une autre taille
// garde l'échelle et le centre de l'ancien). Rend le nombre d'occurrences changées.
int replaceSmartContents(Document& doc, uint64_t contentsId, std::shared_ptr<const Document> c, bool keepSize = true);
// Un objet dynamique du document entier contents (Ouvrir en tant qu'objet dynamique, Importer et incorporer), nommé
// name, placé par placement (identité : à 100 %, en (0, 0)) ; linkedPath : objet lié à ce fichier
Layer smartLayerFromDocument(Document contents, const std::string& name, const std::string& fileName, const Homography& placement = {},
                             const std::string& linkedPath = {}, int64_t linkedStamp = 0);
// Les objets dynamiques liés au fichier path reprennent le contenu c, lu à la date stamp
int relinkSmartObjects(Document& doc, const std::string& path, std::shared_ptr<const Document> c, int64_t stamp = 0);

} // namespace img

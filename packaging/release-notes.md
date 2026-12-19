Imagine 0.17.0 makes it easier to move layers into and out of groups, protects layer masks and adds 22 editable filter layers.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.17.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.17.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.17.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.17.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.17.0/packaging/arch/PKGBUILD).

## What's new

- **Layers and folders.** Drag one or more layers onto the middle of a folder to move them inside. To move them out, drag below the last child and move left until the insertion line reaches the parent level. The canvas previews the move. Hold Alt to copy.
- **Masks.** Select the mask thumbnail, then click the trash can to remove the mask and keep the layer or group and its contents. Linked masks follow nested groups and shapes during transforms. The Magic Eraser leaves masks and alpha channels intact.
- **Filter layers.** Choose Layer › New Filter Layer to apply a filter to the visible layers below it. Change its settings, opacity, blend mode and mask later. Save in `.imagine` to keep these layers editable. Files containing them require Imagine 0.17.0 or later.
- **Painting and presets.** Import and export Photoshop brush libraries (`.abr`) and pattern libraries (`.pat`). The Patterns panel saves your changes between sessions. The History Brush can restore masks and alpha channels.
- **Gradients, frames and artboards.** Edit gradient stops on the canvas, change the aspect ratio of radial and diamond gradients, and resize a frame or its image independently. Add or duplicate an artboard from its edge.
- **Documents.** Imagine, PSD and PSB files remember the selected layers. Load Selection can use the composite image or a color channel even when no layer is selected.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.17.0/todo.md) (in French).

## Français

Imagine 0.17.0 facilite le déplacement des calques entre dossiers, protège les masques de fusion et ajoute 22 calques de filtre modifiables.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.17.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.17.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.17.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.17.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.17.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Calques et dossiers.** Déposez un ou plusieurs calques au centre d’un dossier pour les y ranger. Pour les sortir, glissez sous le dernier enfant puis vers la gauche jusqu’à ce que le trait d’insertion atteigne le niveau voulu. L’image affiche un aperçu. Maintenez Alt pour copier.
- **Masques.** Sélectionnez la vignette du masque puis cliquez sur la corbeille pour retirer le masque en conservant le calque ou le groupe et son contenu. Les masques liés suivent les groupes imbriqués et les formes lors des transformations. La Gomme magique préserve les masques et les couches alpha.
- **Calques de filtre.** Choisissez Calque › Nouveau calque de filtre pour agir sur les calques visibles en dessous. Vous pouvez ensuite modifier les réglages, l’opacité, le mode de fusion et le masque. Enregistrez en `.imagine` pour conserver ces calques modifiables. Les fichiers qui en contiennent nécessitent Imagine 0.17.0 ou une version ultérieure.
- **Peinture et paramètres prédéfinis.** Importez et exportez les bibliothèques de formes (`.abr`) et de motifs (`.pat`) de Photoshop. Le panneau Motifs conserve vos modifications entre les sessions. La Forme d’historique peut restaurer les masques et les couches alpha.
- **Dégradés, cadres et plans de travail.** Modifiez les arrêts sur l’image, réglez le rapport des dégradés radiaux ou en losange et redimensionnez séparément un cadre et son contenu. Ajoutez ou dupliquez un plan de travail depuis son bord.
- **Documents.** Les fichiers Imagine, PSD et PSB mémorisent la sélection des calques. Récupérer la sélection peut utiliser l’image composite ou une composante de couleur même sans calque actif.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.17.0/todo.md).

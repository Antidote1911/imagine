Imagine 0.21.0 brings Photoshop keyboard shortcut import, editable Smart Filters and new ways to place images and PDF pages in your documents.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.21.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.21.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.21.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.21.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.21.0/packaging/arch/PKGBUILD).

## What's new

- **Keyboard shortcuts** can now have up to eight alternatives per command or tool. Import a Photoshop `.kys` or `Keyboard Shortcuts.psp` file, review the changes and match unrecognized commands before applying them. You can also export a `.kys` set.
- **Place images and PDF pages** by dropping them on a canvas or frame. Drop a PDF on the canvas to place up to 16 pages on separate layers. Undo each placement independently.
- **Smart Objects and PSD files** retain more editable filters, including displacement maps, Lens Flare, Chrome and Halftone Pattern. Imagine checks linked files for changes while you work.
- **Filters and warps** have more controls on the canvas. Move Blur Gallery pins, adjust multiple lights, pick a Lens Blur focus point and undo individual Puppet Warp gestures.
- **Color Range** lets you sample directly on the image and preview the mask as you work. Select tonal ranges or find colors outside the current proof profile’s gamut.
- **New Document** lets you save presets, create artboards and set a custom pixel aspect ratio. You can also save and reload Tool Presets libraries and open Photoshop preset files by dropping them into Imagine.
- **History** lets you undo Clear History from the panel until the next edit. Edit › Purge remains permanent.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.21.0/todo.md) (in French).

## Français

Imagine 0.21.0 permet d’importer les raccourcis clavier de Photoshop, de modifier davantage de filtres dynamiques et de placer des images ou des pages PDF directement dans vos documents.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.21.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.21.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.21.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.21.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.21.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Raccourcis clavier**. Ajoutez jusqu’à huit raccourcis supplémentaires par commande ou outil. Importez un fichier Photoshop `.kys` ou `Keyboard Shortcuts.psp`, vérifiez les changements et associez les commandes non reconnues avant de valider. L’export en `.kys` est également disponible.
- **Placement d’images et de pages PDF**. Déposez vos fichiers sur la zone de travail ou dans un cadre. Un PDF déposé sur la zone de travail peut créer jusqu’à 16 calques, un par page. Chaque placement s’annule séparément.
- **Objets dynamiques et fichiers PSD**. Davantage de filtres restent modifiables, dont les cartes de déplacement, le halo, le chrome et la trame de demi-teintes. Imagine surveille les modifications des fichiers liés pendant votre travail.
- **Filtres et déformations**. Déplacez les épingles de la Galerie d’effets de flou, réglez plusieurs sources lumineuses et choisissez le point de netteté du Flou de l’objectif sur l’image. Vous pouvez annuler chaque geste de Déformation de la marionnette.
- **Plage de couleurs**. Prélevez les couleurs sur l’image et suivez le masque en direct. Sélectionnez une plage de tons ou repérez les couleurs hors gamme du profil d’épreuve actif.
- **Nouveau document**. Enregistrez vos formats, créez des plans de travail et personnalisez le rapport largeur/hauteur des pixels. Vous pouvez aussi enregistrer et recharger vos bibliothèques d’outils prédéfinis et déposer des fichiers de paramètres prédéfinis Photoshop dans Imagine.
- **Historique**. Vous pouvez annuler la commande Effacer l’historique du panneau jusqu’à la prochaine modification. La commande Édition › Purger reste définitive.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.21.0/todo.md).

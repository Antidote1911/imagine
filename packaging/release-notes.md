Imagine 0.47.0 edits several raw photos in one window, copies and pastes whole layers, and brings many tools, dialogs and files closer to PhotoCraft and Photoshop.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.47.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.47.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.47.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.47.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.47.0/packaging/arch/PKGBUILD).

## What's new

- **Raw photos** — Several raw photos opened together share one Camera Raw window with a filmstrip. Edit them together, synchronize settings, rate, sort and filter them, then save the whole series to a folder.
- **Copy and paste layers** — Without a selection, Copy takes whole layers. Paste brings them back with their name, mask, styles and editable type. Files copied in your file manager paste as a layer.
- **Compare with Original** — Choose a left/right split, a top/bottom split or the original alone. Styles and type are redrawn at the new image size.
- **Core Tools workspace** — A short toolbar with sixteen slots. The other tools stay behind the "…" button.
- **Rulers and snapping** — Drag the ruler corner to move the zero point. Drawn shapes and transforms can land on whole pixels. Snap, the grid and guides are set for each document.
- **Type** — Enlarged text is redrawn sharp. Justification sets word, letter and glyph spacing, punctuation can hang outside the box, and default type styles can be saved. Start a paragraph with `1.` or `-` to make a list.
- **Layers** — Apply Vector Mask merges a vector mask into the pixels. Drag a mask, an effect or a Smart Filter to another layer. Align and Distribute count linked layers and can align to the canvas.
- **Crop** — A preview replaces the Layers panel while a crop is pending. Perspective Crop follows the pointer, takes units and sets the resolution.
- **Brushes** — The Brushes panel gains a search field, a thumbnail grid and drag-and-drop sorting. An image can be imported as a brush tip.
- **Measurements** — Number fields accept units such as `2 cm`, and New Guide accepts sums such as `100% / 3`.
- **Actions and batches** — More `.atn` steps are read and written, including Batch, Perspective Crop, Open and Flame. A batch can follow the action's own Open and Save As steps.
- **Files** — EXIF, GPS and File Info stay in more formats, including JPEG XL, JPEG 2000 and AVIF. Color Settings and Proof Setup can load an ICC profile. An SVG opens at its physical size.
- **CMYK, Lab and Multichannel** — More filters and tools work on the inks and channels themselves.
- **Undo while transforming** — Undo and Redo step through the changes made to the box.

Some results change to match PhotoCraft. Smart filters and filter layers that use Find Edges, Median, Dust & Scratches, Oil Paint or Clouds may look different when recalculated. Smudge below 100% Strength drags the color less far. Desaturate can give a gray one level darker. New tabs in text stop every half inch; tabs in older files keep their spacing.

The `.imagine` format stays compatible with version 0.46.0. One exception: an alpha channel set to Selected Areas and saved by version 0.46.0 or earlier loads as the opposite selection; tick Invert in Load Selection to get it back.

Saved PSD files have not been opened in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.47.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.47.0/todo.md) (in French).

## Français

Imagine 0.47.0 retouche plusieurs photos RAW dans une même fenêtre, copie et colle des calques entiers, et rapproche de PhotoCraft et de Photoshop beaucoup d'outils, de boîtes et de fichiers.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.47.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.47.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.47.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.47.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.47.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Photos RAW** — Plusieurs photos RAW ouvertes ensemble partagent une fenêtre Camera Raw avec un film fixe. Retouchez-les ensemble, synchronisez les réglages, notez, triez et filtrez-les, puis enregistrez la série dans un dossier.
- **Copier et coller des calques** — Sans sélection, Copier prend les calques entiers. Coller les rend avec leur nom, leur masque, leurs styles et un texte modifiable. Un fichier copié dans votre gestionnaire de fichiers se colle en calque.
- **Comparer avec l'original** — Au choix : divisé gauche/droite, divisé haut/bas ou original seul. Les styles et les textes sont refaits à la nouvelle taille de l'image.
- **Espace de travail Core Tools** — Une barre d'outils courte, à seize emplacements. Les autres outils restent derrière le bouton « … ».
- **Règles et magnétisme** — Faites glisser le coin des règles pour déplacer le point zéro. Les formes dessinées et les transformations peuvent se poser sur des pixels entiers. Magnétisme, grille et repères se règlent pour chaque document.
- **Texte** — Un texte agrandi est redessiné net. La justification règle l'espacement des mots, des lettres et des glyphes, la ponctuation peut dépasser du cadre, et les styles de texte par défaut s'enregistrent. Commencez un paragraphe par `1.` ou `-` pour faire une liste.
- **Calques** — Appliquer le masque vectoriel le fusionne avec les pixels. Faites glisser un masque, un effet ou un filtre dynamique vers un autre calque. Aligner et Répartir comptent les calques liés, et peuvent se régler sur le canevas.
- **Recadrage** — Un aperçu remplace le panneau Calques pendant un recadrage. Le recadrage de perspective suit le pointeur, accepte des unités et fixe la résolution.
- **Pinceaux** — Le panneau Pinceaux gagne une recherche, une grille de vignettes et le rangement par glisser-déposer. Une image s'importe comme forme de pinceau.
- **Mesures** — Les champs acceptent une unité, comme `2 cm`, et Nouveau repère accepte un calcul, comme `100% / 3`.
- **Actions et lots** — Davantage d'étapes `.atn` sont lues et écrites, dont Traitement par lots, Recadrage de perspective, Ouvrir et Flamme. Un traitement par lots peut suivre les étapes Ouvrir et Enregistrer sous de l'action.
- **Fichiers** — EXIF, GPS et Informations restent dans plus de formats, dont JPEG XL, JPEG 2000 et AVIF. Les réglages de couleurs et le format d'épreuve chargent un profil ICC. Un SVG s'ouvre à sa taille physique.
- **CMJN, Lab et Multicouche** — Davantage de filtres et d'outils agissent sur les encres et les couches elles-mêmes.
- **Annuler pendant une transformation** — Annuler et Rétablir parcourent les changements de la boîte.

Certains résultats changent pour suivre PhotoCraft. Les filtres dynamiques et calques de filtre Tracé des contours, Médiane, Antipoussière, Peinture à l'huile et Nuages peuvent changer d'aspect une fois recalculés. Doigt entraîne moins loin la couleur sous 100 % d'intensité. Désaturation peut donner un gris plus sombre d'un niveau. Les tabulations d'un nouveau texte s'arrêtent tous les demi-pouces ; celles d'un ancien fichier gardent leur écart.

Le format `.imagine` reste compatible avec la version 0.46.0. Une exception : une couche alpha réglée sur Zones sélectionnées et enregistrée par la version 0.46.0 ou une version antérieure donne la sélection inverse ; cochez Inverser dans Récupérer la sélection pour la retrouver.

Les PSD enregistrés n'ont pas été ouverts dans Photoshop, et le paquet Windows n'a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.47.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.47.0/todo.md).

Imagine 0.35.0 adds Adobe color books, preserves the color and resolution of scanned photos and gives you more control over paths and shapes.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.35.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.35.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.35.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.35.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.35.0/packaging/arch/PKGBUILD).

## What's new

- **Swatches and color books** — Import Adobe `.acb` books in RGB, CMYK or Lab. Open Color Libraries in the color picker to find the closest swatch or search for an ink by name or number. In the Swatches panel, search by name, group or RGB code, press F2 to rename an item and drag swatches between groups.
- **Scanned photos** — Crop and Straighten Photos opens each photo in a separate document with the scan’s color mode, bit depth, profile and resolution. Select part of a scan to limit the search.
- **Channels and masks** — Calculations keeps 16-bit and 32-bit precision when creating a channel or document. In Calculations and Apply Image, you can now choose a selection as the mask and invert it.
- **Pen tools** — Use the Magnetic option of the Freeform Pen to trace edges. Hold Alt to insert straight segments while drawing freehand, or continue an open path from an endpoint. With the Curvature Pen, drag an anchor to move it or double-click to switch between a curve and a corner.
- **Paths and shapes** — Drag a preset from the Shapes panel onto the canvas to create a shape layer. Organize presets into groups, choose the size of path thumbnails and nudge selected anchor points with the arrow keys. Align Edges snaps rendered edges to pixels while keeping the path editable.
- **Art History Brush** — Try Darken and Lighten or paint longer strokes with the two long curl styles.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.35.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.35.0/todo.md) (in French).

## Français

Imagine 0.35.0 ouvre les livres de couleurs Adobe, conserve les couleurs et la résolution des photos numérisées et facilite la retouche des tracés et des formes.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.35.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.35.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.35.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.35.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.35.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Nuancier et livres de couleurs** — Importez les livres Adobe `.acb` en RVB, CMJN ou Lab. Dans le sélecteur, ouvrez Bibliothèques de couleurs pour trouver la nuance la plus proche ou rechercher une encre par nom ou numéro. Dans le Nuancier, recherchez un nom, un groupe ou un code RVB, renommez un élément avec F2 et déplacez les nuances entre groupes par glisser-déposer.
- **Photos numérisées** — Rogner et redresser les photos ouvre chaque photo dans un document distinct avec le mode de couleur, la profondeur, le profil et la résolution du scan. Sélectionnez une partie du scan pour limiter la recherche.
- **Couches et masques** — Opérations conserve la précision des images à 16 et 32 bits lors de la création d’une couche ou d’un document. Dans Opérations et Appliquer une image, vous pouvez choisir une sélection comme masque et l’inverser.
- **Plumes** — Activez le mode Magnétique de la Plume libre pour suivre les contours. Maintenez Alt pour insérer des segments droits pendant le tracé à main levée ou reprenez un tracé ouvert par une extrémité. Avec la Plume de courbure, déplacez un point d’ancrage ou double-cliquez dessus pour passer d’une courbe à un sommet.
- **Tracés et formes** — Faites glisser une forme du panneau Formes sur l’image pour créer un calque de forme. Classez les formes par groupes, choisissez la taille des vignettes de tracés et déplacez les points sélectionnés avec les flèches. Aligner les bords cale le rendu sur les pixels et conserve le tracé modifiable.
- **Forme d’historique artistique** — Essayez les modes Obscurcir et Éclaircir ou allongez les coups de pinceau avec les deux styles bouclés longs.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.35.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.35.0/todo.md).

Imagine 0.32.0 adds a live preview to Merge to HDR Pro, reads Photoshop HDR Toning presets and lets you reuse color adjustments and measurement scales across images.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.32.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.32.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.32.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.32.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.32.0/packaging/arch/PKGBUILD).

## What's new

- **HDR** — Preview the effect of tone mapping and ghost removal before creating a merged document. Merge to HDR Pro and HDR Toning share a library of Photoshop `.hdt` presets. Use Smoother Edges to reduce halos or mark a point as a corner on the toning curve.
- **Color Lookup** — Apply ICC abstract profiles or RGB device links. Choose data and table order independently for 3D `.cube` files. Imagine keeps these settings in PSD and PSB adjustment layers.
- **Curves and Levels** — Check for clipped channels while dragging the black and white points. Open and save PhotoCraft `.pcrv` curves. Shadows/Highlights also lets you save your own defaults and share settings in JSON files.
- **Replace Color** — Sample directly on the image when the dialog opens. Shift-click to add a sample or Alt-click to subtract. In Match Color, save the source statistics as JSON and reuse them after closing the source.
- **Analysis** — Draw a temporary ruler on the image to set the scale. Apply saved scales or data point selections directly from the Analysis submenus. Export all or selected rows of the Measurement Log to CSV or tab-delimited text.
- **Radial Blur** — The center box shows the direction and length of the blur. Drag to move the center, use the arrow keys to fine-tune it and press Home to recenter.
- **Styles and guides** — Browse styles in a grid, filter by group and rename your presets. With the Move tool, Ctrl-click a guide to add it to or remove it from the selection.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.32.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.32.0/todo.md) (in French).

## Français

Imagine 0.32.0 affiche un aperçu de la fusion HDR, lit les préréglages de virage HDR de Photoshop et permet de réutiliser les réglages de couleur et les échelles de mesure sur plusieurs images.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.32.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.32.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.32.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.32.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.32.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **HDR** — Vérifiez l’effet de la tonalité et de la suppression des fantômes avant de créer le document fusionné. Fusion HDR Pro et Virage HDR partagent les mêmes préréglages Photoshop `.hdt`. Activez Contours plus lisses pour atténuer les halos ou marquez un sommet sur la courbe de tonalité.
- **Correspondance de couleurs** — Appliquez des profils ICC abstraits ou des liens de périphérique RVB. Pour une table 3D `.cube`, choisissez séparément l’ordre des données et celui de la table. Les calques de réglage PSD et PSB conservent ces choix.
- **Courbes et Niveaux** — Repérez les couches écrêtées en déplaçant les points noir et blanc. Chargez et enregistrez les courbes PhotoCraft `.pcrv`. Dans Tons foncés/Tons clairs, mémorisez vos valeurs par défaut et échangez vos réglages au format JSON.
- **Remplacement de couleur** — Prélevez sur l’image dès l’ouverture de la boîte. Maj + clic ajoute un échantillon, Alt + clic le soustrait. Dans Correspondance de la couleur, enregistrez les statistiques de la source en JSON pour les réutiliser après sa fermeture.
- **Analyse** — Tracez une règle temporaire sur l’image pour définir l’échelle. Appliquez vos échelles et vos choix de points de données depuis les sous-menus d’Analyse. Exportez tout ou partie du Journal des mesures en CSV ou en texte tabulé.
- **Flou radial** — Le carré du centre indique la direction et la longueur du flou. Faites glisser le centre, affinez sa position avec les flèches et appuyez sur Début pour le recentrer.
- **Styles et repères** — Parcourez les styles en grille, filtrez-les par groupe et renommez vos préréglages. Avec l’outil Déplacement, Ctrl + clic ajoute un repère à la sélection ou l’en retire.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.32.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.32.0/todo.md).

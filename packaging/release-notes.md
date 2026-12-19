Imagine 0.20.0 lets you preview objects before selecting them, see a selection mask as you paint and turn tool presets into brushes.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.20.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.20.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.20.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.20.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.20.0/packaging/arch/PKGBUILD).

## What's new

- **Object Selection** highlights the object under the pointer. Hold `N` to see every detected object. Customize this shortcut and choose the overlay color, opacity and outline. Object Selection and Select Subject refine edges at full image resolution.
- **Selection Brush** shows the mask as you paint. Hold `Alt` to switch between adding and subtracting. A stroke takes one undo step. Quick Selection now supports Enhance Edge.
- **Magnetic Lasso** follows pen pressure and zoom when placing anchors. Hold `Alt` and drag to draw freehand or click to add a straight segment.
- **Brushes** show more of what you are painting. The Mixer Brush swatch displays the sampled tip. In 8-bit RGB, pen pressure can control Art History Brush size and, at full hardness, opacity. In 8-bit Lab and CMYK, the brush supports Hue, Saturation, Color and Luminosity across multiple color channels.
- **Tool Presets** starts with 21 presets in a new library. Convert a compatible preset to a brush or convert all compatible presets into a new group. Saved libraries stay intact.
- **Patterns and Gradients** offer grid and list views with adjustable thumbnail sizes. More tool settings are accessible in narrow windows.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.20.0/todo.md) (in French).

## Français

Imagine 0.20.0 permet de repérer les objets avant de les sélectionner, de voir le masque pendant le trait et de convertir des outils prédéfinis en formes.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.20.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.20.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.20.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.20.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.20.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Sélection d’objet** met en surbrillance l’objet sous le pointeur. Maintenez `N` pour voir tous les objets détectés. Vous pouvez modifier ce raccourci et régler la couleur, l’opacité et le contour de l’incrustation. Sélection d’objet et Sélectionner le sujet affinent les contours à la résolution de l’image.
- Le **Pinceau de sélection** affiche le masque pendant le trait. Maintenez `Alt` pour passer de l’ajout à la soustraction ou inversement. Un seul Annuler efface le trait. Sélection rapide permet désormais d’améliorer le contour.
- Le **Lasso magnétique** tient compte de la pression du stylet et du zoom pour placer les ancres. Maintenez `Alt` et faites glisser pour tracer à main levée ou cliquez pour poser un segment droit.
- Le **Pinceau mélangeur** affiche la pointe prélevée dans sa vignette. En RVB 8 bits, la pression du stylet peut régler la taille de la Forme d’historique artistique et, à dureté maximale, son opacité. En Lab et CMJN 8 bits, les modes Teinte, Saturation, Couleur et Luminosité sont disponibles sur plusieurs couches de couleur.
- Le panneau **Outils prédéfinis** propose 21 préréglages dans une nouvelle bibliothèque. Convertissez un outil compatible en forme ou réunissez toutes les formes converties dans un nouveau groupe. Les listes enregistrées sont conservées.
- Les panneaux **Motifs et Dégradés** proposent une grille et une liste avec des vignettes redimensionnables. Davantage de réglages restent accessibles dans les fenêtres étroites.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.20.0/todo.md).

Imagine 0.37.0 lets you write along a path or inside a shape, adds textured and dual brushes, and plays most steps of Photoshop actions.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.37.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.37.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.37.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.37.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.37.0/packaging/arch/PKGBUILD).

## What's new

- **Type** — Click a path to write along it, or click inside a closed shape to fill it with text. Alignment, indents, spacing and text direction are now set paragraph by paragraph.
- **Brushes** — Brush Settings gains the Texture, Dual Brush and Brush Pose pages, with a response curve for each control. Imagine reads and writes these pages in `.abr` files. You also get 26 dry, wet and special effects brushes, and can create, group or delete your own.
- **Mixer Brush** — It now follows sampled tips, Shape Dynamics, Scattering, Texture and Transfer. With a pen, pressure now controls its flow.
- **Photoshop actions** — Open, play and save `.atn` files. In the 11 files that come with Photoshop 2027, 21 of 1,673 steps are kept but cannot be played. An action stops at such a step, or when the open document does not suit it.
- **Liquify and Filter Gallery** — Both now fill the Imagine window. Liquify adds a Freeze Lasso and a counterclockwise twirl. You can undo changes to the Filter Gallery stack.
- **Shapes and paths** — Adjust live shapes directly on the image. Shapes with holes and lines with arrowheads combine correctly. Painting symmetry is saved with the document, and you can transform or hide its axis.
- **Color** — In 32-bit documents, type, shapes, fills, gradients and the main painting tools keep colors brighter than white. In CMYK and Lab, Levels and Curves work on each ink or component. Their Auto, Options and eyedropper buttons are no longer offered in these two modes.
- **Workspace** — Assign shortcuts to 138 panel menu commands, and hide or color most panel menu rows. Properties can edit several layers at once. Paste an image on the Home screen to open it.
- **Fixes** — Visible seams between tiles are gone at intermediate zoom levels. We also fixed a crash related to dialog eyedroppers and an options bar that could stay empty after switching tools.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.37.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.37.0/todo.md) (in French).

## Français

Avec Imagine 0.37.0, écrivez le long d’un tracé ou dans une forme, peignez avec des pointes texturées ou doubles et jouez la plupart des étapes des actions Photoshop.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.37.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.37.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.37.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.37.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.37.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Texte** — Cliquez sur un tracé pour écrire le long de sa courbe, ou dans une forme fermée pour la remplir de texte. L’alignement, les retraits, les espaces et le sens de lecture se règlent maintenant paragraphe par paragraphe.
- **Formes de pinceau** — Paramètres de forme gagne les pages Texture, Forme double et Pose du pinceau, avec une courbe de réponse par contrôle. Imagine lit et écrit ces pages dans les fichiers `.abr`. Vous disposez aussi de 26 formes sèches, humides et à effets spéciaux, et pouvez créer, grouper ou supprimer les vôtres.
- **Pinceau mélangeur** — Il suit maintenant les pointes échantillonnées, la Dynamique de forme, la Diffusion, la Texture et le Transfert. Avec un stylet, la pression dose désormais son flux.
- **Actions Photoshop** — Ouvrez, jouez et enregistrez les fichiers `.atn`. Dans les 11 fichiers livrés avec Photoshop 2027, 21 étapes sur 1 673 sont conservées mais ne peuvent pas être jouées. Une action s’arrête sur une telle étape, ou quand le document ouvert ne lui convient pas.
- **Fluidité et Galerie de filtres** — Elles occupent maintenant toute la fenêtre d’Imagine. Fluidité gagne un lasso de blocage et un tourbillon antihoraire. Dans la Galerie de filtres, vous pouvez annuler les changements de la pile.
- **Formes et tracés** — Réglez les formes dynamiques directement sur l’image. Les formes à trous et les traits à pointes se combinent correctement. La symétrie de peinture s’enregistre avec le document, et vous pouvez transformer ou masquer son axe.
- **Couleurs** — En 32 bits, le texte, les formes, les remplissages, les dégradés et les principaux outils de peinture gardent les couleurs plus claires que le blanc. En CMJN et en Lab, Niveaux et Courbes agissent sur chaque encre ou composante. Leurs boutons Auto, Options et pipettes ne sont plus proposés dans ces deux modes.
- **Espace de travail** — Attribuez un raccourci à 138 commandes des menus de panneau, et masquez ou colorez la plupart de leurs lignes. Propriétés règle plusieurs calques à la fois. Collez une image sur l’accueil pour l’ouvrir.
- **Corrections** — Les jonctions visibles entre les tuiles ont disparu aux zooms intermédiaires. Un plantage lié aux pipettes des boîtes est corrigé, ainsi qu’une barre d’options qui pouvait rester vide après un changement d’outil.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.37.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.37.0/todo.md).

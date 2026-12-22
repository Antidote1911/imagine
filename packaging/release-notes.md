Imagine 0.38.0 records most of your work in actions, lets you collapse panels to icons, and needs far less memory for masks.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.38.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.38.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.38.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.38.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.38.0/packaging/arch/PKGBUILD).

## What's new

- **Actions** — Recording now covers the Layers, Channels, Paths and History panels, as well as selection, move, crop, fill, type and transform tools. Turn on Allow Tool Recording to include brush strokes. Save As and Export As keep their format, settings and location. Steps saved to `.atn` files have not been tested in Photoshop.
- **Panels** — Click the double arrow at the top of a column to collapse it to icons, and drag panels onto an icon column to dock them. In full screen, or after pressing Tab, move the pointer to the edge to reveal hidden panels. The status bar now sits below the document.
- **Transform** — Show the reference point, then drag it or pick a spot on the grid to rotate and scale around it. X and Y can be relative. You can also transform chosen points across several subpaths, in a shape or in a vector mask.
- **Move tool** — Pixels you move with a selection stay whole, even past the edge of the document, until you deselect, switch tools or press Enter.
- **Filters** — Filter dialogs gain a preview you can zoom and pan. Path Blur accepts up to 64 paths, each with its own speed and taper. Closing the Filter Gallery stops a long calculation.
- **Memory** — Layer masks and alpha channels take a quarter of the space in 8-bit documents, and a third in 32-bit. A 6000 × 4000 document with ten masked layers drops from 960 to 241 MiB in 8-bit.
- **Painting** — Wet Edges, the Block eraser and Color Replacement follow PhotoCraft more closely. Assign shortcuts to load or clean the Mixer Brush. Hold `H` and the mouse button to see the whole image and jump to another area.
- **Type** — Find and Replace highlights each match, starts at the caret while you type, and asks what to do with hidden or locked layers.
- **Color and export** — Auto in Levels now works in CMYK and Lab, one channel at a time. Exporting an Indexed Color document to PNG-8 keeps its color table.
- **Windows fix** — Plug-ins could all fail from one launch to the next. The cause, a stack limit shared between threads, is fixed.

If you use Wayland, note that docking a panel onto an icon column has only been tested on X11.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.38.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.38.0/todo.md) (in French).

## Français

Imagine 0.38.0 enregistre l’essentiel de votre travail dans les actions, réduit les panneaux en icônes et utilise bien moins de mémoire pour les masques.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.38.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.38.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.38.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.38.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.38.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Actions** — L’enregistrement couvre maintenant les panneaux Calques, Couches, Tracés et Historique, ainsi que les outils de sélection, de déplacement, de recadrage, de remplissage, de texte et de transformation. Activez « Permettre l’enregistrement d’outil » pour inclure les traits de pinceau. Enregistrer sous et Exporter sous gardent leur format, leurs réglages et leur emplacement. Les étapes enregistrées en `.atn` n’ont pas été essayées dans Photoshop.
- **Panneaux** — Cliquez sur la double flèche en tête d’une colonne pour la réduire en icônes, et glissez des panneaux sur une colonne d’icônes pour les y ranger. En plein écran, ou après Tab, amenez le pointeur au bord pour faire paraître les panneaux masqués. La barre d’état se trouve maintenant sous le document.
- **Transformation** — Affichez le point de référence, puis glissez-le ou choisissez une case de la grille pour tourner et redimensionner autour de lui. X et Y peuvent être relatifs. Vous pouvez aussi transformer des points choisis dans plusieurs sous-tracés, une forme ou un masque vectoriel.
- **Outil Déplacement** — Les pixels déplacés avec une sélection restent entiers, même hors du document, jusqu’à la désélection, un changement d’outil ou Entrée.
- **Filtres** — Les boîtes de filtre gagnent un aperçu que vous pouvez agrandir et déplacer. Le Flou de tracé accepte jusqu’à 64 tracés, chacun avec sa vitesse et son effilé. Fermer la Galerie de filtres interrompt un long calcul.
- **Mémoire** — Les masques de fusion et les couches alpha prennent quatre fois moins de place en 8 bits et trois fois moins en 32 bits. Un document de 6000 × 4000 avec dix calques masqués passe de 960 à 241 Mio en 8 bits.
- **Peinture** — Bords humides, la Gomme en mode Carré et Remplacement de couleur suivent PhotoCraft de plus près. Attribuez des raccourcis pour charger ou nettoyer le Pinceau mélangeur. Maintenez `H` et le bouton de la souris pour voir toute l’image et aller à un autre endroit.
- **Texte** — Rechercher et remplacer surligne chaque occurrence, part du curseur pendant la saisie et demande quoi faire des calques masqués ou verrouillés.
- **Couleurs et exportation** — Auto de Niveaux fonctionne maintenant en CMJN et en Lab, une couche à la fois. L’exportation d’un document en Couleurs indexées vers PNG-8 garde sa table des couleurs.
- **Correction sous Windows** — Les modules externes pouvaient tous échouer d’un lancement à l’autre. La cause, une limite de pile commune à tous les fils de calcul, est corrigée.

Si vous utilisez Wayland, sachez que le rangement d’un panneau sur une colonne d’icônes n’a été essayé que sous X11.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.38.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.38.0/todo.md).

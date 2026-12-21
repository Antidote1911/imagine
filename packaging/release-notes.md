Imagine 0.36.0 uses less memory when you explore large photos or fill an area with the Paint Bucket. Navigator now follows Free Transform as you drag.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.36.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.36.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.36.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.36.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.36.0/packaging/arch/PKGBUILD).

## What's new

- **Large images** — The Paint Bucket reads tiles from the active layer or the merged image. Each view caches up to 128 MiB of recently displayed pixels and keeps the visible area available even when it exceeds that limit.
- **Free Transform** — Watch the Navigator thumbnail as you move, resize or warp a layer. It shows the layers covering your work and follows values you enter in the options bar.
- **Brushes** — The pointer traces the shape of a sampled tip and keeps its contrast throughout a stroke. Double-click a brush or group name to rename it. The Mixer Brush symmetry warning lets you finish the stroke before you respond.
- **Channels** — Preview Calculations on the canvas and press Alt+P to compare with the original. Apply Image remembers which layer and channel you chose for each source and mask.
- **Image Size and Paste** — Inspect the resize preview at the document’s bit depth. When you paste into a selection in the source document, Imagine centers the painted pixels even if the copy has transparent margins.
- **Type masks and layer effects** — Type masks use the Quick Mask overlay settings. Inside strokes follow the canvas edge on groups with full-size fills. Drop a gradient on a visible effect to target a pixel layer in Normal mode with Fill at 0%.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.36.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.36.0/todo.md) (in French).

## Français

Imagine 0.36.0 utilise moins de mémoire quand vous parcourez une grande photo ou remplissez une zone au Pot de peinture. Le panneau Navigation suit désormais la transformation manuelle pendant le geste.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.36.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.36.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.36.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.36.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.36.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Grandes images** — Le Pot de peinture lit le calque actif ou l’image fusionnée par tuiles. Chaque vue garde jusqu’à 128 Mio de pixels récemment affichés et conserve la zone visible même si elle dépasse cette limite.
- **Transformation manuelle** — Suivez le déplacement, le redimensionnement ou la déformation d’un calque dans la vignette du panneau Navigation. Elle montre les calques qui le recouvrent et suit les valeurs saisies dans la barre d’options.
- **Formes de pinceau** — Le pointeur suit le contour de la pointe échantillonnée et garde sa couleur pendant le trait. Double-cliquez sur le nom d’une forme ou d’un groupe pour le renommer. L’alerte de symétrie du Pinceau mélangeur vous laisse finir le trait avant de répondre.
- **Couches** — Dans Opérations, affichez le résultat sur le canevas et appuyez sur Alt+P pour le comparer à l’original. Appliquer une image mémorise le calque et la couche choisis pour chaque source et chaque masque.
- **Taille de l’image et collage** — Examinez l’aperçu du redimensionnement dans la profondeur du document. Quand vous collez dans une sélection du document source, Imagine centre les pixels peints même si la copie comporte des marges transparentes.
- **Masques de texte et effets de calque** — Les masques de texte reprennent les réglages du voile du mode Masque. Le contour intérieur d’un groupe suit le bord du canevas quand un remplissage le couvre. Pour cibler un calque de pixels en mode Normal avec un Fond à 0 %, déposez un dégradé sur un effet visible.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.36.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.36.0/todo.md).

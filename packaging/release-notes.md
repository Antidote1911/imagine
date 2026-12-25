Imagine 0.44.0 opens Affinity, EPS and older Illustrator files, and is much faster with documents made of hundreds of layers.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.44.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.44.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.44.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.44.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.44.0/packaging/arch/PKGBUILD).

## What's new

- **Affinity files** — Open `.af`, `.afphoto`, `.afdesign` and `.afpub` files with their pages, groups, masks, pixel layers, and editable shapes and text. Imagine never writes to the original file.
- **EPS and Illustrator files** — Open or place EPS files, and `.ai` files saved without PDF data, at the resolution you choose. A similar system font replaces a font that is missing from the file.
- **Hundreds of layers** — Each layer is drawn only where it can change the image. An Affinity drawing that took 20 seconds to export now takes a fraction of a second.
- **Smart filters** — Puppet Warp, Perspective Warp and plug-ins can be edited again on a smart object. A warped smart object can be converted to layers.
- **Remove tool** — Fills follow the surrounding texture more closely.
- **Blur Gallery and Lighting Effects** — Blur shapes, strobe effects, a movable rotation point and new noise types. Save your own lighting presets and set the ambient light color.
- **Glyphs panel** — Shows the OpenType alternates of a character and inserts them.
- **Spot colors** — Written when you print to a PDF and when you export artboards to PDF.
- **iPhone photos** — Large HEIC photos open with less memory when Imagine uses libheif 1.19 or later.

Affinity adjustment layers, layer effects and text on a path are not imported: Imagine tells you when something is missing. Affinity documents open in 8-bit RGB. Reading was checked on 43 public drawings, but not on a real `.afphoto` or `.afpub` file.

EPS files open as pixels. EPS files saved by Photoshop have not been tried. The new blur, strobe and noise formulas are Imagine's own and were not compared with Photoshop.

A PSD keeps Perspective Warp as a smart filter, but not plug-ins or a Puppet Warp made or changed in Imagine. Saved PSD files have not been opened in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.44.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.44.0/todo.md) (in French).

## Français

Imagine 0.44.0 ouvre les fichiers Affinity, EPS et anciens Illustrator, et va bien plus vite avec les documents à centaines de calques.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.44.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.44.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.44.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.44.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.44.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Fichiers Affinity** — Ouvrez les `.af`, `.afphoto`, `.afdesign` et `.afpub` avec leurs pages, groupes, masques et calques de pixels ; formes et textes restent modifiables. Imagine n'écrit jamais dans le fichier d'origine.
- **EPS et Illustrator** — Ouvrez ou importez les EPS, et les `.ai` enregistrés sans PDF, à la résolution de votre choix. Une police proche du système remplace celle qui manque dans le fichier.
- **Centaines de calques** — Chaque calque n'est dessiné que là où il peut changer l'image. Un dessin Affinity qui s'exportait en 20 secondes ne prend plus qu'une fraction de seconde.
- **Filtres dynamiques** — Déformation de la marionnette, Déformation de perspective et modules externes se modifient à nouveau sur un objet dynamique. Un objet dynamique déformé se convertit en calques.
- **Outil Retirer** — Le remplissage suit mieux la texture qui l'entoure.
- **Galerie d'effets de flou et Eclairage** — Formes de flou, effets stroboscopiques, point de rotation déplaçable et nouveaux types de bruit. Enregistrez vos paramètres d'éclairage et réglez la couleur de la lumière ambiante.
- **Panneau Glyphes** — Montre les variantes OpenType d'un caractère et les insère.
- **Tons directs** — Écrits à l'impression vers un PDF et dans les plans de travail en PDF.
- **Photos d'iPhone** — Les grandes photos HEIC s'ouvrent avec moins de mémoire quand Imagine utilise libheif 1.19 ou plus.

Les calques de réglage, les effets de calque et le texte sur un tracé d'Affinity ne sont pas repris : Imagine le signale quand il manque quelque chose. Les documents Affinity s'ouvrent en RVB 8 bits. La lecture a été vérifiée sur 43 dessins publics, mais pas sur un vrai `.afphoto` ni `.afpub`.

Les EPS s'ouvrent en pixels. Aucun EPS enregistré par Photoshop n'a été essayé. Les nouvelles formules de flou, d'effets stroboscopiques et de bruit sont propres à Imagine et n'ont pas été comparées à Photoshop.

Un PSD garde la Déformation de perspective comme filtre dynamique, mais pas les modules externes ni une marionnette créée ou modifiée dans Imagine. Les PSD enregistrés n'ont pas été ouverts dans Photoshop, et le paquet Windows n'a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.44.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.44.0/todo.md).

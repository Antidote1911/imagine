Imagine 0.49.1 lets you keep working while large files save, makes long tasks cancellable, protects files better, adds a RAW Develop adjustment layer and is faster on large images.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.49.1-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.49.1-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.49.1-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.49.1-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.49.1/packaging/arch/PKGBUILD).

## What's new

- **Work while Imagine saves** — Saving a large document no longer blocks the window. The old file is replaced only once the new one is complete, and Cancel keeps it. Changes made meanwhile are not in the file, and the document stays marked as modified.
- **Long tasks can be cancelled** — Opening and importing files, raw photos, Revert, filters, adjustments, large transforms, linked Smart Objects and the Remove tool no longer freeze the window.
- **Your files are safer** — If another application changed a file, Imagine asks before replacing it. A recovery copy older than the file also asks. An export no longer replaces the file of another open document. Imagine refuses to write some files it could not read back, and transforms that do not fit in memory.
- **OpenRaster fix** — A layer that had been moved could lose pixels in the saved `.ora` file. An `.ora` file written by 0.47.0 or 0.48.0 may be incomplete: save it again from the original.
- **RAW Develop adjustment layer** — The settings of the raw development filter stay editable, with a mask and opacity, in RGB and grayscale.
- **Raw photos** — Saturated highlights are rebuilt from nearby colors, and the shading and distortion corrections in DNG files are applied. RW2, ORF, RAF and CR3 photos keep their shooting data.
- **Type** — Sizes are real points: 24 pt is 100 px at 300 ppi. Existing text keeps its look. Drag the eight handles of a paragraph frame, wrap editable type around a cylinder, tighten characters with Tsume, and find similar fonts. Typing in long, large text is about ten times faster.
- **Transform** — A side handle keeps the proportions; hold Shift to stretch one axis. The Layers panel stays usable during a transform.
- **Curves, Hue/Saturation and Black & White** — Click in the image and drag to adjust the tone or color under the pointer. `Ctrl+Z` undoes the last setting inside a dialog.
- **Windows and panels** — Floating documents are real windows that can move to another screen, except under Wayland. The image stays sharp on high-density screens, and at 100% one image pixel is one screen pixel.
- **Rulers** — They now show when the image is drawn with OpenGL.
- **Number fields** — Type a calculation such as `1920/2`. Double-click an adjustment or filter slider to restore its original value.
- **Speed** — Smudge, Sharpen, Magic Eraser, gradients, patterns and moving a layer are much faster on large images. Large PSD, PSB and OpenRaster files save about twice as fast.
- **Files** — Save as ICO, open XPM2 and deep OpenEXR images, and import Photoshop custom shapes (`.csh`). Render Video writes animated GIF and WebP. Lossy JPEG XL files are smaller.
- **Vector drawings** — Paste a drawing from another application as a Smart Object, pixels, a path or a shape layer.
- **Actions** — Photoshop conditional steps, Save for Web, and type settings are recorded or played.
- **Portable mode** — Create an empty `portable.txt` file next to the program to keep settings and data there.

Some results change to match PhotoCraft or Photoshop. The effects of a filled shape follow its path. Radial Blur in Zoom mode, Wind and Chisel bevels look different. Raw tone settings now act before the camera curve, so a photo may change if you develop it again. A type tool preset saved earlier gives larger text above 72 ppi. `imagine-cli info` now gives type lengths in points.

On Windows, save your existing droplets again.

Version 0.49.0 was tagged but never released: its packages did not build.

Files saved by version 0.48.0 open in 0.49.1. In the other direction, version 0.48.0 refuses an `.imagine` file that contains a RAW Develop adjustment layer, and ignores Tsume and the cylinder warp. If you add imported shapes or pattern groups, earlier versions can no longer read that shape or pattern library.

Saved PSD files have not been opened in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.49.1/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.49.1/todo.md) (in French).

## Français

Imagine 0.49.1 vous laisse travailler pendant l'enregistrement des grands fichiers, permet d'annuler les longs calculs, protège mieux vos fichiers, ajoute un calque de réglage Développement RAW et va plus vite sur les grandes images.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.49.1-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.49.1-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.49.1-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.49.1-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.49.1/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Travaillez pendant l'enregistrement** — Enregistrer un grand document ne bloque plus la fenêtre. L'ancien fichier n'est remplacé qu'une fois le nouveau complet, et Annuler le garde. Ce que vous changez pendant ce temps n'est pas dans le fichier, et le document reste marqué comme modifié.
- **Les longs calculs s'annulent** — Ouvrir et importer un fichier, une photo RAW, Version précédente, les filtres, les réglages, les grandes transformations, les objets dynamiques liés et l'outil Suppression ne figent plus la fenêtre.
- **Vos fichiers sont mieux protégés** — Si une autre application a changé un fichier, Imagine demande avant de le remplacer. Une copie de secours plus ancienne que le fichier le demande aussi. Une exportation ne remplace plus le fichier d'un autre document ouvert. Imagine refuse d'écrire certains fichiers qu'il ne saurait pas relire, et les transformations trop grandes pour la mémoire.
- **OpenRaster corrigé** — Un calque déplacé pouvait perdre des pixels dans le fichier `.ora` enregistré. Un `.ora` écrit par la 0.47.0 ou la 0.48.0 peut être incomplet : enregistrez-le de nouveau depuis l'original.
- **Calque de réglage Développement RAW** — Les réglages du filtre de développement RAW restent modifiables, avec un masque et une opacité, en RVB et en niveaux de gris.
- **Photos RAW** — Les hautes lumières saturées sont reconstruites d'après les couleurs voisines, et les corrections d'ombrage et de distorsion des fichiers DNG sont appliquées. Les photos RW2, ORF, RAF et CR3 gardent leurs données de prise de vue.
- **Texte** — Les tailles sont de vrais points : 24 pt font 100 px à 300 ppp. Les textes existants gardent leur aspect. Tirez les huit poignées d'un cadre de paragraphe, enroulez un texte modifiable autour d'un cylindre, resserrez les caractères avec le Tsume et cherchez les polices similaires. La frappe dans un long texte de grande taille est environ dix fois plus rapide.
- **Transformation** — Une poignée de côté garde les proportions ; maintenez Maj pour étirer un seul axe. Le panneau Calques reste utilisable pendant une transformation.
- **Courbes, Teinte/Saturation et Noir et blanc** — Cliquez dans l'image et faites glisser pour régler le ton ou la couleur sous le pointeur. `Ctrl+Z` défait le dernier réglage dans une boîte.
- **Fenêtres et panneaux** — Les documents flottants sont de vraies fenêtres, qui passent sur un autre écran, sauf sous Wayland. L'image reste nette sur les écrans à haute densité, et à 100 % un pixel de l'image occupe un pixel de l'écran.
- **Règles** — Elles s'affichent maintenant quand l'image est dessinée avec OpenGL.
- **Champs numériques** — Tapez un calcul, par exemple `1920/2`. Double-cliquez sur un curseur de réglage ou de filtre pour lui rendre sa valeur d'origine.
- **Vitesse** — Doigt, Netteté, Gomme magique, dégradés, motifs et déplacement d'un calque sont bien plus rapides sur les grandes images. Les grands PSD, PSB et OpenRaster s'enregistrent environ deux fois plus vite.
- **Fichiers** — Enregistrez en ICO, ouvrez les images XPM2 et OpenEXR profondes, importez les formes personnalisées de Photoshop (`.csh`). Le rendu vidéo écrit des GIF et des WebP animés. Les JPEG XL avec perte sont plus petits.
- **Dessins vectoriels** — Collez un dessin d'une autre application en objet dynamique, en pixels, en tracé ou en calque de forme.
- **Actions** — Les étapes conditionnelles de Photoshop, Enregistrer pour le web et les réglages de texte s'enregistrent ou se jouent.
- **Mode portable** — Créez un fichier vide `portable.txt` à côté du programme pour y garder réglages et données.

Certains résultats changent pour suivre PhotoCraft ou Photoshop. Les effets d'une forme remplie suivent son tracé. Le Flou radial en mode Zoom, la Soufflerie et le biseau ciselé ont un autre aspect. Les réglages de ton RAW agissent maintenant avant la courbe de l'appareil : une photo peut changer si vous la développez de nouveau. Un outil Texte prédéfini enregistré avant donne un texte plus grand au-delà de 72 ppp. `imagine-cli info` donne maintenant les longueurs du texte en points.

Sous Windows, enregistrez de nouveau vos anciens droplets.

La version 0.49.0 a été étiquetée mais jamais publiée : ses paquets ne se construisaient pas.

Les fichiers enregistrés par la version 0.48.0 s'ouvrent dans la 0.49.1. Dans l'autre sens, la version 0.48.0 refuse un fichier `.imagine` qui contient un calque de réglage Développement RAW, et ignore le Tsume et la déformation en cylindre. Si vous ajoutez des formes importées ou des groupes de motifs, les versions d'avant ne savent plus lire cette bibliothèque de formes ou de motifs.

Les PSD enregistrés n'ont pas été ouverts dans Photoshop, et le paquet Windows n'a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.49.1/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.49.1/todo.md).

Imagine 0.39.0 makes brush strokes follow your pointer much more closely, adds a Timeline with video layers, and speaks 33 more languages.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.39.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.39.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.39.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.39.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.39.0/packaging/arch/PKGBUILD).

## What's new

- **Painting** — The brush ring is now the system pointer, so it keeps up with your mouse, and strokes trail far less on large images. Preferences › Cursors lets you choose the painting cursor, its outline and colors. The purple leash is hidden unless you turn it on. If strokes still trail too much for you, set Smoothing to 0%.
- **Timeline and video layers** — Import images, animated GIF or WebP files, or multi-page TIFFs as frames, paint on each one, play them in a loop and export a PNG sequence. Imagine cannot read video files such as MP4 yet. A PSD keeps only the current frame of a video layer, so save to `.imagine` to keep them all.
- **Languages** — The interface is available in 33 more languages. They are partly translated, and the rest appears in English.
- **Command line** — `imagine-cli` converts files, describes a document, runs menu commands and plays actions on a folder, without opening a window. See [the guide](https://github.com/Antidote1911/imagine/blob/v0.39.0/docs/features.md#command-line).
- **Transform** — Pick one of six interpolation methods. A bubble beside the pointer shows the size, distance or angle as you drag. Warp on a smart object reopens the warp you left. Scaling a large 8-bit layer previews several times faster.
- **Clarity and Dehaze** — Use this new adjustment layer to clear or add haze and to strengthen or soften local contrast.
- **Type** — Dynamic Text sizes every line to fill its box. Text edges blend with a gamma, so existing text may look slightly different; turn this off in Edit › Color Settings.
- **Windows and tabs** — Drag a tab to another pane or out into a floating window, and keep several tabs in one floating window. Fit on Screen now enlarges small images too.
- **Actions** — Recording now includes Warp, Puppet Warp, Perspective Warp, Content-Aware Fill, Quick Selection, blending options and path transforms.
- **Selection and pens** — Lassos switch between freehand and straight segments with Alt. The Pen continues an open path. Remove Background now finds the subject itself, and your image stays on your computer.
- **Files** — File › File Info has all its pages and keeps the information it does not edit. Save asks before replacing a file that another application changed.

Your saved panel layout returns to the default once after this update.

Reading animated PSD files made by Photoshop and playing these recorded steps in Photoshop have not been tested.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.39.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.39.0/todo.md) (in French).

## Français

Avec Imagine 0.39.0, le trait suit le pointeur de bien plus près. Un panneau Montage, des calques vidéo et 33 langues de plus arrivent aussi.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.39.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.39.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.39.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.39.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.39.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Peinture** — L’anneau du pinceau est maintenant le pointeur du système : il suit la souris sans traîner, et le trait prend bien moins de retard sur les grandes images. Préférences › Curseurs permet de choisir le curseur de peinture, son contour et ses couleurs. La corde violette reste cachée tant que vous ne l’activez pas. Si le trait traîne encore trop à votre goût, mettez Lissage à 0 %.
- **Montage et calques vidéo** — Importez des images, des GIF ou WebP animés ou des TIFF de plusieurs pages, peignez sur chaque image, lisez-les en boucle et exportez une suite PNG. Imagine ne lit pas encore les fichiers vidéo comme le MP4. Un PSD ne garde que l’image actuelle d’un calque vidéo : enregistrez en `.imagine` pour les garder toutes.
- **Langues** — L’interface existe dans 33 langues de plus. Leur traduction est partielle, et le reste s’affiche en anglais.
- **Ligne de commande** — `imagine-cli` convertit des fichiers, décrit un document, lance des commandes de menu et joue des actions sur un dossier, sans ouvrir de fenêtre. Voir [le guide](https://github.com/Antidote1911/imagine/blob/v0.39.0/docs/features.fr.md#ligne-de-commande).
- **Transformation** — Choisissez parmi six méthodes d’interpolation. Une bulle près du pointeur montre la taille, la distance ou l’angle pendant le geste. Déformation rouvre celle déjà appliquée à un objet dynamique. L’aperçu d’un grand calque 8 bits redimensionné est plusieurs fois plus rapide.
- **Clarté et correction du voile** — Ce nouveau calque de réglage retire ou ajoute du voile, et renforce ou adoucit le contraste local.
- **Texte** — Le Texte dynamique ajuste chaque ligne à la largeur de son bloc. Les bords du texte sont fondus avec un gamma : un texte existant peut donc changer légèrement d’aspect. Ce réglage se désactive dans Édition › Couleurs.
- **Fenêtres et onglets** — Glissez un onglet vers un autre cadre ou dans une fenêtre flottante, qui peut en contenir plusieurs. Ajuster à l’écran agrandit aussi les petites images.
- **Actions** — L’enregistrement couvre aussi Déformation, Déformation de la marionnette, Déformation de perspective, Remplissage d’après le contenu, Sélection rapide, les options de fusion et la transformation des tracés.
- **Sélections et plumes** — Alt fait passer les lassos de la main levée aux segments droits. La Plume reprend un tracé ouvert. Supprimer l’arrière-plan trouve maintenant le sujet lui-même, sans que l’image quitte votre ordinateur.
- **Fichiers** — Fichier › Informations a toutes ses pages et garde les données qu’il ne modifie pas. Enregistrer demande avant de remplacer un fichier changé par un autre logiciel.

La disposition des panneaux enregistrée revient une fois à celle de départ après cette mise à jour.

La lecture de PSD animés créés par Photoshop et celle de ces étapes d’action dans Photoshop n’ont pas été essayées.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.39.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.39.0/todo.md).

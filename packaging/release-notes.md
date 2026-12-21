Imagine 0.34.0 adds self-contained SVG export, new Quick Export formats and live feedback while retouching and moving layers.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.34.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.34.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.34.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.34.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.34.0/packaging/arch/PKGBUILD).

## What's new

- **Shapes** — Preview custom dashes, gaps and offsets. Click with the Line tool to enter a length, angle and weight. Change the angle in Properties to rotate the line around its midpoint without changing its length.
- **SVG** — Export the document or individual layers at several sizes. Simple solid shapes at the top of an sRGB document remain editable paths. Photos, effects and other complex content are embedded as PNG images.
- **WebP and OpenEXR** — Choose lossless WebP or set its quality independently of JPEG. Quick Export also supports linear OpenEXR with high dynamic range. When you enter a different supported file extension, Quick Export uses that format.
- **GIF and PNG-8** — Export As and Quick Export now build a palette from the image. Both use a 50% transparency threshold. GIF blends the remaining edges over white and PNG-8 keeps their colour.
- **Retouching** — See the Healing Brush blend light and colour as you paint. The Clone Source overlay follows edits when Auto Hide is off. Alt-click the last Displace filter to reuse its map and adjust the settings.
- **Alignment** — Smart Guides work with shapes, paths and selections. The Move tool shows equal gaps between layers. Hold Ctrl to measure distances to another layer or the canvas edges.
- **Photo settings** — Exchange Black & White presets with Photoshop using `.blw` files. Pixel aspect ratios are saved in Imagine, PSD and PSB files and shared between views.
- **Workspaces and measurements** — Optionally save keyboard shortcuts, menus and the toolbar with a workspace. Select **Keep log between sessions** in the Measurement Log to save measurements and document names locally. This is off by default.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.34.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.34.0/todo.md) (in French).

## Français

Imagine 0.34.0 ajoute l’export SVG autonome, de nouveaux formats d’exportation rapide et des aperçus pendant la retouche et le déplacement des calques.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.34.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.34.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.34.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.34.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.34.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Formes** — Prévisualisez les tirets, les espaces et leur décalage. Un clic avec l’outil Trait permet de saisir longueur, angle et épaisseur. Dans Propriétés, changez l’angle pour faire pivoter le trait autour de son milieu en gardant sa longueur.
- **SVG** — Exportez le document ou les calques choisis en plusieurs tailles. Les formes unies simples en haut de la pile d’un document sRVB restent des tracés modifiables. Les photos, les effets et les compositions complexes sont intégrés en PNG.
- **WebP et OpenEXR** — Choisissez le WebP sans perte ou réglez sa qualité indépendamment du JPEG. L’exportation rapide accepte aussi l’OpenEXR linéaire pour les images HDR. Si vous saisissez une autre extension prise en charge, elle détermine le format du fichier.
- **GIF et PNG-8** — Exporter sous et Exportation rapide calculent la palette à partir de l’image, avec un seuil de transparence à 50 %. Le GIF mélange les bords conservés avec du blanc et le PNG-8 garde leur couleur.
- **Retouche** — Le Correcteur montre le raccord de lumière et de couleur pendant le trait. L’incrustation de la Source de duplication suit les retouches quand le masquage automatique est désactivé. Alt + clic sur le dernier filtre Dispersion rouvre sa carte et ses réglages.
- **Alignement** — Les repères commentés accompagnent les formes, les tracés et les sélections. L’outil Déplacement indique les espacements égaux entre les calques. Maintenez Ctrl pour mesurer les distances à un autre calque ou aux bords du canevas.
- **Réglages photo** — Échangez des préréglages Noir et blanc avec Photoshop au format `.blw`. Le format des pixels est partagé entre les vues et conservé dans les fichiers Imagine, PSD et PSB.
- **Espaces de travail et mesures** — Vous pouvez mémoriser les raccourcis, les menus et la barre d’outils avec une disposition. Dans le Journal des mesures, cochez **Conserver le journal** pour enregistrer localement les mesures et les noms des documents. Cette option est désactivée par défaut.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.34.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.34.0/todo.md).

Imagine 0.30.0 fixes WebP opening and shape movement, adds photo formats and lets you export several color lookup tables in one step.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.30.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.30.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.30.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.30.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.30.0/packaging/arch/PKGBUILD).

## What's new

- **Move tool** — When you drag a rectangle, ellipse, polygon or other shape, its fill and stroke now follow the blue outline. This also works with the arrow keys.
- **WebP** — Open and save WebP files even without the Qt WebP plugin. Imagine reads EXIF orientation, transparency and embedded color profiles. You can import animated WebP frames as layers.
- **Color Lookup Tables** — Choose File › Export › Color Lookup Tables to write 3DL, CUBE, CSP and ICC files together. Use the visible RGB layer stack or select the adjustments to include.
- **Photo formats** — Open and save still JPEG XL and JPEG 2000 (JP2) images, and export 8-bit or 10-bit AVIF. Choose three, four or five scans for progressive JPEGs.
- **TIFF and Smart Objects** — Open 8-bit grayscale, RGB and CMYK TIFFs with modern JPEG compression. More Photoshop TIFFs retain editable layers. You can relink a missing Smart Object from its preview and update all linked copies together.
- **DDS** — Choose layer transparency or a named alpha channel. Transparent edges stay cleaner in smaller mipmaps.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.30.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.30.0/todo.md) (in French).

## Français

Imagine 0.30.0 corrige l’ouverture des WebP et le déplacement des formes, ajoute des formats photo et permet d’exporter plusieurs tables de correspondance des couleurs en une seule fois.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.30.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.30.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.30.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.30.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.30.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Outil Déplacement** — Quand vous déplacez un rectangle, une ellipse, un polygone ou une autre forme, son fond et son contour suivent le tracé bleu. Les flèches du clavier fonctionnent aussi.
- **WebP** — Ouvrez et enregistrez des fichiers WebP même sans le module WebP de Qt. Imagine lit l’orientation EXIF, la transparence et les profils colorimétriques. Vous pouvez importer les images d’un WebP animé en calques.
- **Tables de correspondance des couleurs** — Dans Fichier › Exportation › Tables de correspondance des couleurs, créez ensemble les fichiers 3DL, CUBE, CSP et ICC. Utilisez les calques visibles en RVB ou sélectionnez les réglages à inclure.
- **Formats photo** — Ouvrez et enregistrez des images fixes en JPEG XL et JPEG 2000 (JP2), et exportez en AVIF 8 ou 10 bits. Pour un JPEG progressif, choisissez trois, quatre ou cinq balayages.
- **TIFF et objets dynamiques** — Ouvrez les TIFF à compression JPEG moderne en gris, RVB et CMJN 8 bits. Davantage de TIFF Photoshop gardent leurs calques modifiables. Rétablissez le lien d’un objet dynamique depuis son aperçu pour actualiser toutes ses copies liées.
- **DDS** — Choisissez la transparence des calques ou une couche alpha nommée. La réduction des niveaux de détail préserve mieux les bords transparents.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.30.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.30.0/todo.md).

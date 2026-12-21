Imagine 0.31.0 brings Lensfun profiles to individual photos and entire folders, expands support for layered TIFF files and adds automatic Focus Area settings.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.31.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.31.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.31.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.31.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.31.0/packaging/arch/PKGBUILD).

## What's new

- **Lens Correction** — Use Search Online to download the Lensfun catalog. Pick a lens and apply its profile to one photo or a folder. Imagine uses each file’s EXIF data locally and keeps the selected profile available offline.
- **TIFF** — Save editable Photoshop layers in Intel byte order. Choose JPEG compression for opaque 8-bit grayscale, RGB or CMYK composites while keeping the layers lossless. Export Layers to Files also offers JPEG-compressed TIFFs with a white background.
- **Focus Area** — Auto estimates both noise and the in-focus range from the image. Adjust either value without losing your brush edits. Set the range to zero to select the entire image.
- **Retouching** — Content-Aware Fill shows preview progress and cancels outdated calculations. The Patch tool keeps texture at full resolution while you drag a large selection and finishes the lighting adjustment on release.
- **Content-Aware Move** — The selected pixels follow the pointer as you drag. Press Esc to cancel. A large selection shows a reduced preview before the final result when you use Transform On Drop.
- **Layer styles** — Make Default now remembers each effect across restarts. Press F2 in the Styles panel to rename your own groups and styles.
- **DICOM** — Open a multi-frame file or use File › Scripts › Load Multiple DICOM Files to import a folder as numbered layers. Supported compression includes lossless RLE, baseline JPEG and JPEG 2000.
- **DDS** — Open HDR BC6H and BC7 textures. Cube faces and DX10 texture arrays open as named layers.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.31.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.31.0/todo.md) (in French).

## Français

Imagine 0.31.0 permet de corriger une photo ou un dossier entier avec les profils Lensfun, étend la prise en charge des TIFF avec calques et automatise la sélection des zones nettes.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.31.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.31.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.31.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.31.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.31.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Correction de l’objectif** — Utilisez Rechercher en ligne pour télécharger le catalogue Lensfun. Choisissez un objectif et appliquez son profil à une photo ou à un dossier. Imagine lit localement les données EXIF de chaque fichier et garde le profil disponible hors connexion.
- **TIFF** — Enregistrez les calques Photoshop modifiables dans l’ordre des octets Intel. Pour une image composite opaque en gris, RVB ou CMJN 8 bits, vous pouvez choisir la compression JPEG tout en conservant les calques sans perte. Calques vers fichiers propose aussi le TIFF compressé en JPEG sur fond blanc.
- **Zone de mise au point** — Les deux cases Auto estiment le bruit et la plage de netteté sur l’image. Ajustez chaque valeur sans perdre les retouches au pinceau. Réglez la plage à zéro pour sélectionner toute l’image.
- **Retouche** — Le remplissage d’après le contenu indique la progression de l’aperçu et interrompt les calculs dépassés. Pour les grandes sélections, l’outil Pièce conserve la texture à pleine résolution pendant le glisser et termine le raccord de lumière au relâchement.
- **Déplacement basé sur le contenu** — Les pixels sélectionnés suivent le pointeur. Échap annule le geste. Avec Transformer en cas de dépôt, un aperçu réduit précède le rendu complet des grandes sélections.
- **Styles de calque** — Définir par défaut mémorise chaque effet après redémarrage. Appuyez sur F2 dans le panneau Styles pour renommer vos groupes et vos styles.
- **DICOM** — Ouvrez un fichier contenant plusieurs images ou utilisez Fichier › Scripts › Chargement de plusieurs fichiers DICOM pour importer un dossier en calques numérotés. Imagine lit notamment les compressions RLE sans perte, JPEG de base et JPEG 2000.
- **DDS** — Ouvrez les textures HDR BC6H et les textures BC7. Les faces d’un cube et les tableaux de textures DX10 s’ouvrent en calques nommés.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.31.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.31.0/todo.md).

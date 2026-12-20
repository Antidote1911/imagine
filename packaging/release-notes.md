Imagine 0.24.0 opens camera raw files, keeps layers in TIFF files and lets you compare an exported image with its original at the same zoom level.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.24.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.24.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.24.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.24.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.24.0/packaging/arch/PKGBUILD).

## What's new

- **Camera Raw** opens raw files from supported cameras in 16 bits. Check sharpness at 100%, inspect clipping and crop or straighten the photo. Embed the raw file in a Smart Object in an Imagine document to revisit the development settings later.
- **Photo formats** now include HEIF, HEIC and AVIF input. Save a layered TIFF with a merged preview, or write a flattened copy. Imagine also reads and writes supported Camera Raw Smart Filter settings in PSD and PSB files.
- Two new **adjustment layers** let you adjust clarity and dehaze a photo or add grain. Paint adjustments through a mask, reduce noise separately in each RGB channel and apply lens profiles using the focal length and aperture recorded by the camera.
- **Selections** are easier to refine with the add and subtract brushes in Focus Area. Save your Color Range samples and adjust Hue/Saturation with the eyedroppers.
- **Image Processor** can apply the first raw photo’s settings to a batch, preserve subfolders, skip existing files and save a report.
- **Export As** shows the original and the encoded file side by side. Zoom and pan both views together, then check each output size or layer. Export layers, layer comps and artboards as PNG-8 or Targa (24 or 32 bits).
- **JPEG metadata** now preserves the eight Basic fields from File Info. Export As and Quick Export can remove them or keep just copyright and contact details. Imagine stops before replacing the file if the XMP packet exceeds 65,504 bytes.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.24.0/todo.md) (in French).

## Français

Imagine 0.24.0 ouvre les fichiers RAW, conserve les calques dans les TIFF et permet de comparer une image exportée à son original au même niveau de zoom.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.24.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.24.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.24.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.24.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.24.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Camera Raw** ouvre en 16 bits les fichiers RAW des appareils compatibles. Vérifiez la netteté à 100 %, repérez les zones écrêtées, recadrez ou redressez la photo. Incorporez le RAW dans un objet dynamique au format Imagine pour reprendre le développement plus tard.
- Imagine ouvre les images **HEIF, HEIC et AVIF**. Vous pouvez enregistrer un TIFF à calques avec une image fusionnée ou une copie aplatie. Les PSD et PSB conservent les réglages reconnus du filtre dynamique Camera Raw.
- Deux nouveaux **calques de réglage** permettent de modifier la clarté et le voile ou d’ajouter du grain. Appliquez vos réglages au pinceau, réduisez le bruit séparément sur chaque couche RVB et corrigez l’objectif selon la focale et l’ouverture enregistrées par l’appareil.
- Affinez la sélection dans **Zone de mise au point** avec les pinceaux d’ajout et de soustraction. Enregistrez vos prélèvements dans Plage de couleurs et ajustez la teinte et la saturation avec les pipettes.
- **Le Processeur d’images** peut appliquer à une série les réglages du premier RAW, conserver les sous-dossiers, ignorer les fichiers existants et enregistrer un bilan.
- **Exporter sous** affiche côte à côte l’original et le fichier relu. Agrandissez et déplacez les deux vues ensemble, puis contrôlez chaque taille de sortie ou chaque calque. Les calques, compositions et plans de travail s’exportent aussi en PNG-8 et en Targa 24 ou 32 bits.
- **Les JPEG** conservent les huit champs élémentaires de Fichier › Informations. Exporter sous et Exportation rapide permettent de les retirer ou de garder uniquement le copyright et les coordonnées. Si le paquet XMP dépasse 65 504 octets, Imagine signale le dépassement et laisse le fichier existant intact.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.24.0/todo.md).

Imagine 0.19.0 brings background previews to Select and Mask, supports all 14 Paint.NET blend modes and preserves FITS and DPX metadata through edits.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.19.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.19.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.19.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.19.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.19.0/packaging/arch/PKGBUILD).

## What's new

- **Select and Mask** updates the preview in the background as you refine an edge. Only the latest result appears. Turn on High Quality Preview to see the mask at full resolution.
- **Color Decontaminate** now works across the entire layer, including pixels outside the canvas. Both this command and Decontaminate Colors in Select and Mask preserve individual CMYK inks and 32-bit highlights.
- **Paint.NET** files now open with all 14 blend modes. Save as `.imagine` to keep them all. When a PSD or PSB export must replace a mode with Normal, Imagine identifies the affected layer.
- **FITS and DPX** metadata survives a round trip through `.imagine`. FITS keeps observation details such as the object and exposure time. DPX keeps the project, frame rate and timecode. When exporting 32-bit FITS or PFM files, Imagine converts profiled colors in floating point and preserves untagged sample values.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.19.0/todo.md) (in French).

## Français

Imagine 0.19.0 calcule l’aperçu de Sélectionner et masquer en arrière-plan, prend en charge les 14 modes de fusion de Paint.NET et conserve les métadonnées FITS et DPX pendant les retouches.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.19.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.19.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.19.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.19.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.19.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Sélectionner et masquer** actualise l’aperçu en arrière-plan pendant que vous affinez le contour. Seul le dernier résultat s’affiche. Activez Aperçu haute qualité pour voir le masque à pleine résolution.
- **Décontamination des couleurs** traite désormais le calque entier, y compris les pixels hors du document. Cette commande et l’option Décontaminer les couleurs de Sélectionner et masquer préservent les encres CMJN et les hautes lumières en 32 bits.
- Les fichiers **Paint.NET** (`.pdn`) s’ouvrent avec leurs 14 modes de fusion. Enregistrez au format `.imagine` pour les conserver tous. Si l’export PSD ou PSB doit remplacer un mode par Normal, Imagine indique le calque concerné.
- Les métadonnées **FITS et DPX** sont conservées même après un passage par le format `.imagine`. Vous retrouvez notamment l’objet observé et le temps de pose en FITS, le projet, la cadence et le code temporel en DPX. À l’export FITS ou PFM 32 bits, Imagine convertit les couleurs des images avec profil en virgule flottante et conserve les valeurs des images sans profil.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.19.0/todo.md).

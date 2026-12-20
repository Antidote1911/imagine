Imagine 0.27.0 adds local lens profiles to Smart Filters and batch processing, expands retouching controls and gives you more choices when saving images.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.27.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.27.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.27.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.27.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.27.0/packaging/arch/PKGBUILD).

## What's new

- **Lens Correction** finds recent LCP profiles by camera and lens. Smart Filters and actions retain the profile and settings. Batch processing can use subject distance from EXIF.
- **Saving and resizing** adds separate controls for thumbnails and composite images, JPEG matte colors, TIFF layout options, 16-bit Targa and DDS BC4/BC5. Image Size previews resampling with zoom and pan.
- **Retouching** supports Shape Dynamics and Scattering. Blur, Sharpen and Smudge share Strength. Protect Detail avoids repeatedly sharpening the same pixels under overlapping stamps at one center.
- **Beauty Retouch 2.1** includes four presets and three tabs sharing one preview. Download the updated plug-in below.
- **Navigation** supports spring-loaded tool shortcuts, pinch to zoom and optional trackpad rotation. Fit and Fill take rotated views and pixel aspect ratio into account.
- **Custom Filter** loads and saves Photoshop `.acf` files. Drag a gradient on the image while the Gradient Fill dialog is open, or reset its alignment.
- Color samplers follow perspective crops. This release also fixes reused TIFF metadata and improves feedback for the Art History Brush and Paint Bucket.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.27.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.27.0/todo.md) (in French).

## Français

Imagine 0.27.0 étend la correction d’objectif aux filtres dynamiques et au traitement par lots, enrichit la retouche et propose de nouvelles options d’enregistrement.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.27.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.27.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.27.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.27.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.27.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Correction de l’objectif** retrouve les profils LCP récents par boîtier et objectif. Les filtres dynamiques et les actions conservent le profil et les réglages. Le traitement par lots peut utiliser la distance du sujet inscrite dans les EXIF.
- **Enregistrement et dimensions** permettent de choisir séparément la vignette et l’image fusionnée, la couleur de cache JPEG et la disposition des données TIFF. Targa 16 bits et DDS BC4/BC5 sont disponibles. Taille de l’image propose un aperçu du rééchantillonnage avec zoom et déplacement.
- **Retouche** prend en charge Dynamique de forme et Diffusion. Goutte d’eau, Netteté et Doigt partagent l’Intensité. Protéger les détails évite les renforcements répétés lorsque plusieurs tampons ont le même centre.
- **Retouche beauté 2.1** propose quatre préréglages et trois onglets avec un aperçu commun. Le module mis à jour figure dans les téléchargements.
- **Navigation** permet de maintenir un raccourci pour utiliser un outil temporairement, de zoomer par pincement et d’activer la rotation au pavé tactile. Le cadrage tient compte de la rotation et du format des pixels.
- **Filtre Personnalisé** charge et enregistre les fichiers Photoshop `.acf`. Dans Remplissage en dégradé, faites glisser le dégradé sur l’image ou réinitialisez son alignement.
- Les points d’échantillonnage suivent le recadrage en perspective. Cette version corrige aussi la reprise de métadonnées TIFF et précise les alertes de la Forme d’historique artistique et du Pot de peinture.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.27.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.27.0/todo.md).

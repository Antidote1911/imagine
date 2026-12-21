Imagine 0.33.0 lets you exchange Photoshop adjustment presets, fine-tune Smart Sharpen and reopen the last filter with its settings.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.33.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.33.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.33.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.33.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.33.0/packaging/arch/PKGBUILD).

## What's new

- **Adjustment presets** — The gear menu opens and saves Photoshop Levels (`.alv`), Curves (`.acv` and `.amp`), Channel Mixer (`.cha`), Exposure (`.eap`), Selective Color (`.asv`) and Hue/Saturation (`.ahu`) files. Use AMP to keep all 256 values of a pencil curve. Removing a preset from the list leaves your file on disk.
- **Smart Sharpen** — Choose Gaussian, Lens or Motion Blur. Set the direction of motion with the angle dial. Adjust the fade amount, tonal width and radius separately for shadows and highlights.
- **Last Filter** — Alt-click the first item in the Filter menu when its name ends in an ellipsis to reopen the previous settings. A regular click repeats the filter immediately.
- **Auto corrections** — Auto Tone, Auto Contrast and Auto Color now use the clipping percentages and target colors saved in Levels or Curves.
- **Wave and Radial Blur** — Scale horizontal and vertical waves independently. Smart Filters in PSD and PSB files retain the center of Radial Blur.
- **Color Halftone** — Set a separate screen angle for each of the four CMYK inks, including black. Only the relevant channels are enabled for grayscale images and masks.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.33.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.33.0/todo.md) (in French).

## Français

Imagine 0.33.0 permet d’échanger des préréglages avec Photoshop, d’affiner la netteté et de rouvrir le dernier filtre avec ses réglages.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.33.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.33.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.33.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.33.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.33.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Préréglages** — La roue dentée charge et enregistre les fichiers Photoshop de Niveaux (`.alv`), Courbes (`.acv` et `.amp`), Mélangeur de couches (`.cha`), Exposition (`.eap`), Correction sélective (`.asv`) et Teinte/Saturation (`.ahu`). Choisissez AMP pour garder les 256 valeurs d’une courbe au crayon. Retirer un préréglage de la liste conserve son fichier.
- **Netteté optimisée** — Choisissez le flou à corriger parmi Flou gaussien, Flou de l’objectif et Flou directionnel. Réglez la direction du mouvement avec le cadran. Ajustez séparément l’estompage, la gamme de tons et le rayon des tons foncés et des tons clairs.
- **Dernier filtre** — Quand le nom du premier élément du menu Filtre se termine par « … », maintenez Alt et cliquez pour rouvrir les réglages précédents. Un clic simple répète immédiatement le filtre.
- **Corrections automatiques** — Ton, Contraste et Couleur automatiques reprennent les pourcentages d’écrêtage et les couleurs cibles enregistrés dans Niveaux ou Courbes.
- **Onde et Flou radial** — Réglez séparément les échelles horizontale et verticale des ondes. Les filtres dynamiques des fichiers PSD et PSB conservent le centre du flou radial.
- **Demi-teintes couleur** — Choisissez un angle de trame pour chacune des quatre encres CMJN, noir compris. Seules les couches utiles sont actives sur une image en niveaux de gris ou un masque.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.33.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.33.0/todo.md).

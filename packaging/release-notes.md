Imagine 0.23.0 lets you compare the histogram before and after an adjustment, check the tones in a single layer and get an exact pixel count on large photos.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.23.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.23.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.23.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.23.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.23.0/packaging/arch/PKGBUILD).

## What's new

- **Histogram** can show the entire image, the selected layer or the result up to the active adjustment layer. During a preview, the original histogram stays visible as an outline. Numbered markers show your color samples.
- **Large photos** update in the background. When the histogram uses a sample, double-click the graph or click the warning triangle to count every pixel. Set Cache Levels to 1 in Preferences › Performance to always use the full image.
- **Crop** lets you move and rotate the photo under a fixed frame. Press P to switch to classic mode. Start from the bounds of a selection and check the frame dimensions in Info as you drag.
- **Navigator and Info** make it easier to inspect details. Ctrl-drag in the Navigator thumbnail to zoom into an area. Customize the Info readouts and Ctrl-drag with the Eyedropper to move a color sampler.
- **History** can keep later states when you go back and try a different edit. You can also exclude layer visibility changes from History.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.23.0/todo.md) (in French).

## Français

Imagine 0.23.0 permet de comparer l’histogramme avant et après un réglage, d’examiner les tons d’un seul calque et de compter précisément les pixels des grandes photos.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.23.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.23.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.23.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.23.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.23.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Histogramme** affiche l’image entière, le calque sélectionné ou le résultat jusqu’au calque de réglage actif. Pendant un aperçu, le tracé d’origine reste visible en superposition. Des repères numérotés indiquent vos échantillons de couleur.
- **Sur les grandes photos**, le calcul se fait en arrière-plan. Quand l’histogramme repose sur un échantillon, double-cliquez sur le graphique ou cliquez sur le triangle pour compter tous les pixels. Pour un calcul toujours exact, réglez Niveaux de cache sur 1 dans Préférences › Performances.
- **Recadrage** permet de déplacer et de tourner la photo sous un cadre fixe. Appuyez sur P pour passer au mode classique. Vous pouvez reprendre les limites d’une sélection et suivre les dimensions du cadre dans Informations.
- **Navigation et Informations** facilitent l’examen des détails. Maintenez Ctrl et tracez une zone dans la vignette de Navigation pour l’agrandir. Personnalisez les lectures du panneau Informations et déplacez un échantillon avec Ctrl et la Pipette.
- **Historique** peut conserver les états suivants quand vous revenez en arrière pour essayer une autre retouche. Vous pouvez aussi exclure les changements de visibilité des calques de l’historique.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.23.0/todo.md).

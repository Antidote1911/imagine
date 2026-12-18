Imagine 0.15.1 is a corrective release that follows PhotoCraft's latest changes.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.15.1-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.15.1-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.15.1-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.15.1-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Red Eye**: a dark, saturated red pupil is no longer taken for skin and is now corrected.
- **Snapping**: after a move, the moved layer is a snapping target again, also for a guide dragged from a ruler.
- **Modes**: the Brightness/Contrast adjustment layer is unavailable in Bitmap and Indexed Color; Quick Mask is refused in Bitmap with an alert; Image › Mode history states are named after the menu item.
- **Measurement Log**: "Ruler N", "Count N" and "Measurement N" each have their own counter; scaled areas are rounded to six significant digits.
- **Display**: the Info panel shows "0.0°" instead of "-0.0°"; the Alt + right-drag brush preview follows the brush opacity; Pattern Preview tile bounds use the reference light blue.

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.15.1/todo.md) (in French).

## Français

Imagine 0.15.1 est une version de corrections qui suit les derniers changements de PhotoCraft.

- **Windows (installateur)** : `Imagine-0.15.1-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.15.1-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.15.1-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Yeux rouges** : une pupille rouge sombre et saturée n'est plus prise pour de la peau et elle est corrigée.
- **Magnétisme** : après un déplacement, le calque déplacé redevient une cible du magnétisme, aussi pour un repère tiré d'une règle.
- **Modes** : le calque de réglage Luminosité/Contraste n'est pas disponible en Bitmap ni en Couleurs indexées ; le Mode Masque est refusé en Bitmap par une alerte ; les états d'historique d'Image › Mode portent le nom de la ligne du menu.
- **Journal des mesures** : « Règle N », « Comptage N » et « Mesure N » ont chacun leur compteur ; les surfaces à l'échelle sont arrondies à six chiffres significatifs.
- **Affichage** : le panneau Informations affiche « 0,0° » au lieu de « -0,0° » ; l'aperçu de la forme par Alt + clic droit suit l'opacité de la forme ; les limites des carreaux de l'aperçu du motif prennent le bleu clair de Photoshop.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.15.1/todo.md).

Imagine 0.13.0 brings live shapes, panel menus, layer style and gradient libraries, preference search and layer deselection, following PhotoCraft's latest changes.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.13.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.13.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.13.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.13.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Live shapes**: rectangles, ellipses, triangles, polygons, stars and lines stay editable in the Properties panel (size, corner radii, sides, star ratio, line weight), and keep their settings in PSD files.
- **Panel menus**: Layers, Properties, Swatches (in groups, with .aco, .act, .ase, .gpl and .css swatch files), Character, Character and Paragraph Styles, Brush Settings, Tool Presets, Histogram and Info panels have their menus.
- **Libraries**: gradients (.grd) and layer styles (.asl) can be imported, exported and managed.
- **Layers**: Select › Deselect Layers (also by clicking the empty space of the Layers panel); drag several layers together in the Layers panel, Alt drags copies; drop layers on another document to copy them there; vector masks on groups.
- **Preferences**: a search field filters the pages and suggests settings.
- **And more**: Contact Sheet II in centimetres and with Mode and Depth; Edit › Customize the Save dialog's file formats; Ctrl+Alt zoom variants; Fit and Fill on Screen for floating windows; the Info panel shows the Ruler's angle and lengths; update checks every hour.
- **Fix**: Content-Aware Scale no longer crashes when Imagine is built with link-time optimisation (Arch Linux `makepkg`).

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.13.0/todo.md) (in French).

## Français

Imagine 0.13.0 apporte les formes dynamiques, les menus des panneaux, les bibliothèques de styles et de dégradés, la recherche dans les Préférences et la désélection des calques, en suivant les derniers changements de PhotoCraft.

- **Windows (installateur)** : `Imagine-0.13.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.13.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.13.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Formes dynamiques** : rectangles, ellipses, triangles, polygones, étoiles et traits restent modifiables dans le panneau Propriétés (taille, rayons des angles, côtés, rapport de l'étoile, épaisseur du trait) et gardent leurs réglages dans les PSD.
- **Menus des panneaux** : Calques, Propriétés, Nuancier (en groupes, avec les fichiers .aco, .act, .ase, .gpl et .css), Caractère, Styles de caractères et de paragraphes, Paramètres de forme, Outils prédéfinis, Histogramme et Informations ont leur menu.
- **Bibliothèques** : dégradés (.grd) et styles de calque (.asl) s'importent, s'exportent et se gèrent.
- **Calques** : Sélection › Désélectionner les calques (aussi par un clic dans l'espace vide du panneau Calques) ; plusieurs calques glissés ensemble dans le panneau Calques, Alt pour leurs copies ; des calques déposés sur un autre document y sont copiés ; masques vectoriels sur les groupes.
- **Préférences** : un champ de recherche filtre les pages et propose des réglages.
- **Et aussi** : Planche contact II en centimètres, avec Mode et Profondeur ; Édition › Personnaliser les formats de fichier de la boîte Enregistrer ; variantes Ctrl+Alt du zoom ; Ajuster et Remplir l'écran pour les fenêtres flottantes ; le panneau Informations montre l'angle et les longueurs de la Règle ; recherche des mises à jour toutes les heures.
- **Correction** : Échelle basée sur le contenu ne plante plus quand Imagine est compilé avec l'optimisation à l'édition de liens (`makepkg` d'Arch Linux).

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.13.0/todo.md).

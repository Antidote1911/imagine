Imagine 0.12.0 brings Photoshop's Contextual Task Bar to selections, masks, transforms, cropping, frames and image layers, and follows PhotoCraft's latest changes to window layouts and the interface.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.12.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.12.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.12.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.12.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Contextual Task Bar** (Window › Contextual Task Bar): a floating bar under what you are working on. For a selection: Modify selection, Invert, Create mask, Fill, New adjustment layer, Deselect. For a targeted layer mask: Subtract from or Add to mask, Density and Feather, Disable mask, Mask view. For Free Transform: rotate 90°, flip, Cancel, Done. For the Crop tool: presets, Straighten, Cancel, Done. For a frame: Import or Replace Image, fitting, stroke. For an image layer: Select Subject, Free Transform, Add image. Drag it by its grip; pin or reset its position from its ⋯ menu.
- **Free Transform**: Rotate 90° and Flip now turn the open transform box instead of the layer underneath.
- **Window layouts**: 2-up, 3-up, 4-up and 6-up keep documents that are already split into panes or floating windows; Consolidate All to Tabs joins them in pane order; Tile fills its grid column by column.
- **Interface**: saved menu and keyboard shortcut sets (Save, New, Delete); Delete and Reset Pixel Aspect Ratio presets; a Notifications page in Preferences with quiet mode and rich tool tips showing what each tool does.
- **Menus** follow PhotoCraft's catalogue, with the commands not yet available shown greyed in place.

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.12.0/todo.md) (in French).

## Français

Imagine 0.12.0 apporte la barre des tâches contextuelle de Photoshop pour la sélection, les masques, la transformation, le recadrage, les cadres et les calques d'image, et suit les derniers changements de PhotoCraft pour la disposition des fenêtres et l'interface.

- **Windows (installateur)** : `Imagine-0.12.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.12.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.12.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Barre des tâches contextuelle** (Fenêtre › Barre des tâches contextuelle) : une barre flottante sous ce sur quoi on travaille. Sélection : Modifier la sélection, Inverser, Créer un masque, Remplir, Nouveau calque de réglage, Désélectionner. Masque de fusion ciblé : Soustraire du masque ou Ajouter au masque, Densité et Contour progressif, Désactiver le masque, Affichage du masque. Transformation manuelle : rotations de 90°, symétries, Annuler, Terminé. Recadrage : paramètres prédéfinis, Redresser, Annuler, Terminé. Cadre : Importer ou Remplacer l'image, ajustement, contour. Calque d'image : Sélectionner le sujet, Transformation manuelle, Ajouter une image. On la déplace par sa poignée ; son menu ⋯ épingle ou réinitialise sa position.
- **Transformation manuelle** : Rotation de 90° et Symétrie font tourner la boîte ouverte, et non plus le calque dessous.
- **Disposition des fenêtres** : 2, 3, 4 et 6 vues gardent les documents déjà répartis dans des cadres ou des fenêtres flottantes ; Tout regrouper dans des onglets les réunit dans l'ordre des cadres ; Mosaïque remplit sa grille colonne par colonne.
- **Interface** : ensembles de menus et de raccourcis clavier enregistrés (Enregistrer, Nouveau, Supprimer) ; Supprimer et Réinitialiser les formats des pixels ; page Notifications des Préférences, avec le mode silencieux et des info-bulles enrichies qui disent ce que fait chaque outil.
- **Menus** : ils suivent le catalogue de PhotoCraft ; les commandes pas encore faites sont présentes et grisées.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.12.0/todo.md).

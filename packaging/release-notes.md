Imagine 0.15.0 brings Vanishing Point, the RAW Develop filter, the live Gradient tool, save options for JPEG, TIFF, Targa and DDS, many new file formats and the Cylinder warp, following PhotoCraft's latest changes.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.15.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.15.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.15.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.15.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Filters**: Filter › Vanishing Point (perspective planes, paste, perspective clone stamp); Filter › RAW Develop Filter (the Camera Raw workspace with its panels, before/after view and .xmp settings); Layer › AI Blend into Scene (needs an AI service).
- **Gradient tool**: the live Gradient mode makes a Gradient fill layer you edit on the image (stops, midpoints, angle, scale) and in the Properties panel; drop a gradient from the Gradients panel onto the image; on a layer mask, gray levels follow the method.
- **Saving**: JPEG, TIFF, Targa and DDS Options dialogs; new formats: Targa, DDS, FITS, DPX/Cineon, IFF, Netpbm, OpenRaster, Krita, GIMP and Paint.NET (read only), and color lookup tables.
- **Transform**: Warp's Cylinder style, the Custom… grid and several selected anchors.
- **Paths**: clipping path, symmetry from a path, free transform of a path alone, deleting a single segment.
- **Channels panel**: New Channel… dialog (also Alt-click on the new channel button); drag an alpha channel to reorder it or onto a footer button.
- **History**: snapshots and the History Brush source; the Patch tool shows the repair while dragging; Content-Aware Move's Transform On Drop.
- **And more**: shape strokes over inner effects, dragging the pattern of a Pattern Fill, the Mixer Brush symmetry warning, Preferences › Reset All Warning Dialogs.

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.15.0/todo.md) (in French).

## Français

Imagine 0.15.0 apporte le Point de fuite, le Filtre de développement RAW, l'outil Dégradé dynamique, les options d'enregistrement JPEG, TIFF, Targa et DDS, de nombreux formats de fichiers et la Déformation Cylindre, en suivant les derniers changements de PhotoCraft.

- **Windows (installateur)** : `Imagine-0.15.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.15.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.15.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Filtres** : Filtre › Point de fuite (plans en perspective, collage, tampon en perspective) ; Filtre › Filtre de développement RAW (l'espace de travail Camera Raw avec ses panneaux, l'affichage avant/après et les paramètres .xmp) ; Calque › Fondre dans la scène (IA) (demande un service d'IA).
- **Outil Dégradé** : le mode dynamique crée un calque de remplissage Dégradé que l'on règle sur l'image (arrêts, points milieux, angle, échelle) et dans le panneau Propriétés ; un dégradé se dépose du panneau Dégradés sur l'image ; sur un masque de fusion, les niveaux de gris suivent la méthode.
- **Enregistrement** : boîtes Options JPEG, TIFF, Targa et DDS ; nouveaux formats : Targa, DDS, FITS, DPX/Cineon, IFF, Netpbm, OpenRaster, Krita, GIMP et Paint.NET (en lecture), et tables de correspondance des couleurs.
- **Transformation** : style Cylindre de la Déformation, grille Personnalisée… et sélection de plusieurs points.
- **Tracés** : tracé de détourage, symétrie d'après un tracé, transformation libre d'un tracé seul, suppression d'un segment.
- **Panneau Couches** : boîte Nouvelle couche… (aussi par Alt + clic sur « Créer une couche ») ; une couche alpha se glisse pour changer l'ordre ou sur un bouton du bas.
- **Historique** : instantanés et source de la forme d'historique ; l'outil Pièce montre la réparation pendant le glisser ; Transformer en cas de dépôt pour le Déplacement basé sur le contenu.
- **Et aussi** : contour des formes par-dessus les effets intérieurs, glisser du motif d'un remplissage, avertissement de symétrie du Pinceau mélangeur, Préférences › Réinitialiser toutes les boîtes d'avertissement.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.15.0/todo.md).

Imagine 0.3.0 completes the toolbar (all 71 Photoshop tools work), reads Filter Factory filters and comes with a Windows installer.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.3.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps.
- **Windows (portable)**: `Imagine-0.3.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.3.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.3.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Filter › Plug-ins › Install Plug-in…
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Adjustment Brush** (B): a stroke creates an adjustment layer (Levels, Curves, Exposure…) that is already visible, and paints its mask. The options bar has Add, Subtract, Choose an Object and Overlay.
- **Frame tool** (K): draws rectangle, ellipse, triangle, polygon or custom-shape frames, with an optional stroke.
  - Drawn over a layer, a frame takes that layer as its image, clipped to the frame's shape.
  - Dragging inside a frame moves its image.
  - An empty frame shows a placeholder.
  - New in the Layer menu: Layer › New › Frame from Layers… and Convert to Frame.
- **Artboard tool** (V): draws artboards, or places them with a click in preset sizes.
  - Artboards clip their layers and paint their background.
  - The canvas grows to hold all the artboards.
  - New in the menus: Layer › New › Artboard…, Artboard from Group, Artboard from Layers…, and View › Show › Artboard Names.
- **Filter Factory filters**: Imagine reads the formulas of `.8bf` filters made with Filter Factory, and of `.afs`, `.txt` and `.pff` settings files, then applies them. The plug-in code itself is never loaded.
- **Plug-ins menu**: Manage Plug-ins… lists the installed plug-ins, and lets you turn each one off or uninstall it.
- Fixed:
  - two memory leaks;
  - an error when closing the window, inside the docking library;
  - the default font on systems without a desktop theme.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.3.0/todo.md) (in French).

## Français

Imagine 0.3.0 complète la barre d'outils (les 71 outils de Photoshop sont faits), lit les filtres Filter Factory et s'installe sous Windows avec un installateur.

- **Windows (installateur)** : `Imagine-0.3.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées.
- **Windows (portable)** : `Imagine-0.3.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.3.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Filtre › Modules externes › Installer un module externe…
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Pinceau de réglage** (B) : un trait crée un calque de réglage (Niveaux, Courbes, Exposition…), déjà visible, et peint son masque. La barre d'options propose Ajouter, Soustraire, Choisir un objet et Incrustation.
- **Outil Image** (K) : trace des cadres rectangle, ellipse, triangle, polygone ou forme personnalisée, avec un contour facultatif.
  - Tracé sur un calque, le cadre prend ce calque comme image, découpée par sa forme.
  - Glisser dans un cadre déplace son image.
  - Un cadre vide se signale par un repère.
  - Nouveau dans le menu Calque : Calque › Nouveau › Cadre d'après des calques… et Convertir en cadre.
- **Outil Plan de travail** (V) : trace des plans de travail, ou les pose d'un clic à une taille prédéfinie.
  - Les plans découpent leurs calques et peignent leur fond.
  - Le canevas s'agrandit pour contenir tous les plans.
  - Nouveau dans les menus : Calque › Nouveau › Plan de travail…, d'après un groupe, d'après des calques…, et Affichage › Afficher › Noms des plans de travail.
- **Filtres Filter Factory** : Imagine lit les formules des filtres `.8bf` produits avec Filter Factory, et des fichiers de réglages `.afs`, `.txt` et `.pff`, puis les applique. Le code des modules n'est jamais chargé.
- **Menu Modules externes** : Gérer les modules externes… liste les modules installés, et permet de désactiver ou de désinstaller chacun d'eux.
- Corrigé :
  - deux fuites de mémoire ;
  - une erreur à la fermeture de la fenêtre, dans la bibliothèque des panneaux ;
  - la police par défaut sur les systèmes sans thème de bureau.

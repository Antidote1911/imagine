Imagine 0.6.0 adds the Filter Gallery and Puppet Warp.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.6.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 on Windows offers this version by itself (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.6.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.6.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.6.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Filter Gallery** (Filter › Filter Gallery…): the 47 filters of Photoshop's gallery (Artistic, Brush Strokes, Distort, Sketch, Stylize, Texture), stacked as effect layers that can be hidden, added, deleted and reordered, with thumbnails and a zoomable preview. It also works as a smart filter and in actions.
- **Puppet Warp** (Edit › Puppet Warp): pins on a mesh over the layer's opaque pixels, deformed as rigidly as possible.
  - Rigid, Normal and Distort modes, Density, Expansion, Show Mesh, pin depth and fixed rotation (Alt-drag).
  - Alt-click removes a pin; Ctrl+Z and Ctrl+Shift+Z step through the pins; Enter applies, Esc cancels.
  - A linked layer mask follows.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.6.0/todo.md) (in French).

## Français

Imagine 0.6.0 ajoute la Galerie de filtres et la Déformation de la marionnette.

- **Windows (installateur)** : `Imagine-0.6.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 sous Windows propose lui-même cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.6.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.6.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Galerie de filtres** (Filtre › Galerie de filtres…) : les 47 filtres de la galerie de Photoshop (Artistiques, Contours, Distorsion, Esquisse, Esthétiques, Textures), empilés en calques d'effet qu'on peut masquer, ajouter, supprimer et réordonner, avec vignettes et aperçu zoomable. Elle marche aussi en filtre dynamique et dans les actions.
- **Déformation de la marionnette** (Edition › Déformation de la marionnette) : des épingles sur un maillage posé sur les pixels opaques du calque, déformé le plus rigidement possible.
  - Modes Rigide, Normal et Distorsion, Densité, Extension, Afficher le maillage, profondeur des épingles et rotation fixe (Alt + glisser).
  - Alt + clic supprime une épingle ; Ctrl+Z et Ctrl+Maj+Z reviennent sur les épingles ; Entrée applique, Echap annule.
  - Le masque de fusion lié suit.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.6.0/todo.md).

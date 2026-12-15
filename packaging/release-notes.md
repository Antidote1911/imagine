Imagine 0.7.0 adds Perspective Warp.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.7.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.7.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.7.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.7.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Perspective Warp** (Edit › Perspective Warp): in Layout mode, draw planes along the image's perspective; a corner dropped near another plane's corner snaps to it and links the planes. In Warp mode, drag the corners and the image follows, without tearing along shared edges.
  - Automatic straightening of near-vertical and near-horizontal edges, or both; Shift-click straightens one edge; Remove Warp.
  - Ctrl+Z and Ctrl+Shift+Z step through the planes; Enter applies, Esc cancels. A linked layer mask follows.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.7.0/todo.md) (in French).

## Français

Imagine 0.7.0 ajoute la Déformation de perspective.

- **Windows (installateur)** : `Imagine-0.7.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.7.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.7.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Déformation de perspective** (Edition › Déformation de perspective) : en mode Disposition, tracer des plans qui suivent la perspective de l'image ; un coin lâché près du coin d'un autre plan s'y aimante et lie les plans. En mode Déformation, glisser les coins : l'image suit, sans déchirure aux arêtes communes.
  - Redressement automatique des arêtes presque verticales, presque horizontales, ou des deux ; Maj + clic redresse une arête ; Supprimer la déformation.
  - Ctrl+Z et Ctrl+Maj+Z reviennent sur les plans ; Entrée applique, Echap annule. Le masque de fusion lié suit.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.7.0/todo.md).

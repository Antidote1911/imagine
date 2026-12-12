Imagine 0.2.0 adds WebAssembly plug-ins, a skin retouching filter and the complete Zoom tool.

[Version française plus bas](#français)

## Downloads

- **Linux** — `Imagine-0.2.0-linux-x86_64.AppImage`: `chmod +x Imagine-0.2.0-linux-x86_64.AppImage`, then run it.
- **Windows** — `Imagine-0.2.0-windows-x64.zip`: unzip it anywhere and run `imagine.exe`.
- **Beauty retouch plug-in** — `beauty-retouch.wasm`: in Imagine, Filter › Plug-ins › Install Plug-in…
- **Arch Linux** — `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **WebAssembly plug-ins**: filters run in a sandbox, with the same interface as PhotoCraft (the same `.wasm` files work in both). Install them from Filter › Plug-ins. See [docs/plugins.md](https://github.com/Antidote1911/imagine/blob/v0.2.0/docs/plugins.md).
- **Plug-in preview**: zoom, pan and drag a Before/After line. Only the visible area is computed, in the background, so large images stay responsive.
- **Beauty retouch** plug-in: fine, medium and large skin smoothing, redness and shine correction, adjustable skin mask. The result goes on a separate layer.
- **Zoom tool**: scrubby zoom, zoom marquee, continuous zoom, Zoom All Windows, Resize Windows to Fit, Fill Screen, temporary zoom shortcuts and the matching preferences.
- Menus taller than the screen now scroll.
- Fixed: dragging document tabs.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.2.0/todo.md) (in French).

## Français

Imagine 0.2.0 apporte les modules externes WebAssembly, un filtre de retouche de la peau et l'outil Zoom complet.

- **Linux** : `Imagine-0.2.0-linux-x86_64.AppImage` — le rendre exécutable (`chmod +x`) puis le lancer.
- **Windows** : `Imagine-0.2.0-windows-x64.zip` — le décompresser où l'on veut et lancer `imagine.exe`.
- **Module Retouche beauté** : `beauty-retouch.wasm` — dans Imagine, Filtre › Modules externes › Installer un module externe…
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Modules externes WebAssembly** : des filtres exécutés dans un bac à sable, avec la même interface que PhotoCraft (les mêmes fichiers `.wasm` marchent dans les deux). Voir [docs/plugins.fr.md](https://github.com/Antidote1911/imagine/blob/v0.2.0/docs/plugins.fr.md).
- **Aperçu des modules** : zoom, déplacement et ligne avant/après à tirer. Seule la zone visible est calculée, en arrière-plan : les grandes images restent fluides.
- **Retouche beauté** : lissage fin, moyen et large, rougeurs, brillances, masque de peau réglable. Le résultat va sur un calque séparé.
- **Outil Zoom** : zoom dynamique, rectangle de zoom, zoom continu, zoom de toutes les fenêtres, ajustement des fenêtres, Plein écran, raccourcis temporaires et préférences associées.
- Les menus plus hauts que l'écran défilent.
- Corrigé : le déplacement des onglets de documents.

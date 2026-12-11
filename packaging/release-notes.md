First public release of Imagine, a layer-based image editor in C++ 20 and Qt 6 whose interface is laid out like Photoshop.

[Version française plus bas](#français)

## Downloads

- **Linux** — `Imagine-0.1.0-linux-x86_64.AppImage`: `chmod +x Imagine-0.1.0-linux-x86_64.AppImage`, then run it.
- **Windows** — `Imagine-0.1.0-windows-x64.zip`: unzip it anywhere and run `imagine.exe`.
- **Arch Linux** — `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## Highlights

- Photoshop layout: options bar, toolbar with all 71 tools (68 working), complete menus (538 of 673 commands working, the rest greyed out in place), panels of the "Essentials" workspace.
- Layers, groups, masks, vector masks, clipping masks, layer styles, adjustment and fill layers, text layers, shapes and paths.
- Selections (marquee, lasso, magnetic lasso, magic wand, quick and object selection, Color Range, Select Subject…), Select › Modify, Quick Mask.
- Painting and retouching: brushes with presets, mixer brush, healing and clone tools, history brushes, gradients, Content-Aware Fill.
- Image › Adjustments and the Filter menu (blur, sharpen, noise, distort, stylize, render, Liquify, Lens Correction, Blur Gallery…).
- GPU display (OpenGL) with automatic software fallback.
- Native layered format `.imagine`; opens and exports the common image formats.
- Interface in English and French: it follows the system language on first launch and can be changed in Edit › Preferences › Interface.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/master/todo.md) (in French).

## Français

Première version publique d'Imagine, éditeur d'images à calques en C++ 20 et Qt 6, à l'interface organisée comme celle de Photoshop.

- **Linux** : `Imagine-0.1.0-linux-x86_64.AppImage` — le rendre exécutable (`chmod +x`) puis le lancer.
- **Windows** : `Imagine-0.1.0-windows-x64.zip` — le décompresser où l'on veut et lancer `imagine.exe`.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

L'interface existe en français et en anglais : au premier lancement elle suit la langue du système ; on la change dans Edition › Préférences › Interface. Les écarts connus avec Photoshop sont notés dans `todo.md`.

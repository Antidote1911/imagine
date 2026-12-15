Imagine 0.10.0 aligns and blends photos (panoramas, extended focus), and keeps layer masks and alpha channels in 16 and 32 bits.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.10.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.10.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.10.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.10.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Edit › Auto-Align Layers**: six projections (auto, perspective, collage, cylindrical, spherical, reposition), vignette removal and geometric distortion.
- **Edit › Auto-Blend Layers**: panorama or image stack (extended focus), seamless tones and colors, fill of transparent areas.
- **File › Automate › Photomerge**: a panorama from a folder or the open documents.
- **Masks and channels in 16 and 32 bits**: layer masks, Smart Filter masks, alpha and spot channels now have the document's depth, when painting, transforming, converting, and in PSD, TIFF and `.imagine` files. Selections stay in 8 bits.

PSD support has not been tried in Photoshop itself: keep a copy of your original files. A 16-bit or 32-bit `.imagine` file saved by this version still opens in 0.9.0, with its masks in 8 bits.

## Still computed in 8 bits

In a 16-bit, 32-bit, CMYK or Lab document, the following still go through 8 bits: the pixels they change lose precision, the others stay exact.

- All filters except the blurs of the Blur menu, including the Filter Gallery, Blur Gallery, Liquify, Lens Correction, sharpening, noise and plug-ins.
- Copy and Paste, Content-Aware Scale, content-aware fill and patterns.
- The stamp, healing, Patch, Content-Aware Move, Remove, history brush, Smudge, Blur, Sharpen, Dodge, Burn, Sponge, Mixer Brush, Color Replacement and Background Eraser tools.
- Layer › Matting, rasterized type and shapes, Smart Object contents, and the shape of layer effects.
- Selections, and the display of multichannel images.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.10.0/todo.md) (in French).

## Français

Imagine 0.10.0 aligne et fusionne des photos (panoramas, mise au point étendue), et garde les masques de fusion et les couches alpha en 16 et 32 bits.

- **Windows (installateur)** : `Imagine-0.10.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.10.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.10.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Édition › Alignement automatique des calques** : six projections (automatique, perspective, collage, cylindrique, sphérique, repositionner), suppression du vignetage et distorsion géométrique.
- **Édition › Fusion automatique des calques** : panorama ou pile d'images (mise au point étendue), tons et couleurs continus, remplissage des zones transparentes.
- **Fichier › Automatisation › Photomerge** : un panorama à partir d'un dossier ou des documents ouverts.
- **Masques et couches en 16 et 32 bits** : masques de fusion, masques filtrants, couches alpha et de ton direct ont la profondeur du document, pour la peinture, les transformations, les conversions, et dans les fichiers PSD, TIFF et `.imagine`. Les sélections restent en 8 bits.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine. Un fichier `.imagine` en 16 ou 32 bits enregistré par cette version s'ouvre encore dans la 0.9.0, avec ses masques en 8 bits.

### Encore calculé en 8 bits

Dans un document 16 bits, 32 bits, CMJN ou Lab, ce qui suit passe encore par 8 bits : les pixels changés perdent en précision, les autres restent exacts.

- Tous les filtres sauf les flous du menu Flou, dont Galerie de filtres, Galerie d'effets de flou, Fluidité, Correction de l'objectif, netteté, bruit et modules externes.
- Copier et Coller, Échelle basée sur le contenu, remplissage d'après le contenu et motifs.
- Les outils tampons, correcteurs, Pièce, Déplacement selon le contenu, Suppression, formes d'historique, Doigt, Goutte d'eau, Netteté, Densité, Éponge, Pinceau mélangeur, Remplacement de couleur et Gomme d'arrière-plan.
- Les commandes Calque › Cache, les textes et formes pixellisés, le contenu des objets dynamiques et la forme des effets de calque.
- Les sélections et l'affichage des images multicouches.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.10.0/todo.md).

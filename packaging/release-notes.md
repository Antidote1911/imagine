Imagine 0.9.0 opens and saves Photoshop files (PSD), and works in CMYK, Lab, grayscale, 16 and 32 bits, with ICC profiles.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.9.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.9.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.9.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.9.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Photoshop files**: PSD and PSB open and save with their layers, groups, masks, styles, adjustment layers, type, shapes and Smart Objects. This is new and has not been tried in Photoshop itself: keep a copy of your original files.
- **Color modes and depth**: Bitmap, Grayscale, Duotone, Indexed Color, CMYK, Lab and Multichannel; 16 and 32 bits per channel.
- **Color management**: Color Settings, Assign Profile, Convert to Profile, proofs through a CMYK profile, Gamut Warning; the image is shown through its profile.
- **Files**: 16-bit PNG, TIFF in 8, 16 and 32 bits, CMYK JPEG, OpenEXR, Radiance HDR, with the ICC profile.
- **PDF**: each page opens as an artboard; saved PDFs keep type and simple shapes as vectors.
- **Channels**: spot channels, Split Channels and Merge Channels.
- **Tools and sliders**: names, starting values and ranges are now those of PhotoCraft, and a value in px, % or ° can be dragged with the mouse button held.
- Many improvements to the Crop, Move, brush, Remove, frame and type tools.

## Still computed in 8 bits

In a 16-bit, 32-bit, CMYK or Lab document, the following still go through 8 bits: the pixels they change lose precision, the others stay exact.

- All filters except the blurs of the Blur menu, including the Filter Gallery, Blur Gallery, Liquify, Lens Correction, sharpening, noise and plug-ins.
- Copy and Paste, Content-Aware Scale, content-aware fill and patterns.
- The stamp, healing, Patch, Content-Aware Move, Remove, history brush, Smudge, Blur, Sharpen, Dodge, Burn, Sponge, Mixer Brush, Color Replacement and Background Eraser tools.
- Layer › Matting, rasterized type and shapes, Smart Object contents, and the shape of layer effects.
- Masks, selections, alpha channels and multichannel images.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.9.0/todo.md) (in French).

## Français

Imagine 0.9.0 ouvre et enregistre les fichiers Photoshop (PSD), et travaille en CMJN, Lab, niveaux de gris, 16 et 32 bits, avec les profils ICC.

- **Windows (installateur)** : `Imagine-0.9.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.9.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.9.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Fichiers Photoshop** : les PSD et PSB s'ouvrent et s'enregistrent avec leurs calques, groupes, masques, styles, calques de réglage, textes, formes et objets dynamiques. C'est récent, et pas essayé dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.
- **Modes de couleur et profondeur** : Bitmap, Niveaux de gris, Bichromie, Couleurs indexées, CMJN, Lab et Multicouche ; 16 et 32 bits par couche.
- **Gestion des couleurs** : Couleurs…, Attribuer un profil, Convertir en profil, épreuve par un profil CMJN, Couleurs non imprimables ; l'image s'affiche à travers son profil.
- **Fichiers** : PNG 16 bits, TIFF en 8, 16 et 32 bits, JPEG CMJN, OpenEXR, Radiance HDR, avec le profil ICC.
- **PDF** : chaque page s'ouvre en plan de travail ; les PDF enregistrés gardent les textes et les formes simples en vecteurs.
- **Couches** : tons directs, Diviser les couches et Fusionner les couches.
- **Outils et curseurs** : noms, valeurs de départ et plages sont ceux de PhotoCraft ; une valeur en px, % ou ° se règle aussi en la faisant glisser, bouton de la souris enfoncé.
- Nombreuses améliorations des outils Recadrage, Déplacement, pinceaux, Suppression, cadres et texte.

### Encore calculé en 8 bits

Dans un document 16 bits, 32 bits, CMJN ou Lab, ce qui suit passe encore par 8 bits : les pixels changés perdent en précision, les autres restent exacts.

- Tous les filtres sauf les flous du menu Flou, dont Galerie de filtres, Galerie d'effets de flou, Fluidité, Correction de l'objectif, netteté, bruit et modules externes.
- Copier et Coller, Échelle basée sur le contenu, remplissage d'après le contenu et motifs.
- Les outils tampons, correcteurs, Pièce, Déplacement selon le contenu, Suppression, formes d'historique, Doigt, Goutte d'eau, Netteté, Densité, Éponge, Pinceau mélangeur, Remplacement de couleur et Gomme d'arrière-plan.
- Les commandes Calque › Cache, les textes et formes pixellisés, le contenu des objets dynamiques et la forme des effets de calque.
- Les masques, les sélections, les couches alpha et les images multicouches.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.9.0/todo.md).

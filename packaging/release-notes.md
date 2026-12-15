Imagine 0.10.1 fixes painting and filters after a conversion to CMYK, and computes filters in the document's own mode and depth.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.10.1-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.10.1-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.10.1-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.10.1-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Fixed: CMYK after a conversion**. After Image › Mode › CMYK Color, black ink and transparency went back to their previous values at each change: painting or filtering a transparent layer had no effect. If you used 0.10.0 this way, check the black channel of your images.
- **Filters in 16 and 32 bits, CMYK, Lab and grayscale**: the Filter menu, Filter Gallery, Blur Gallery, Liquify and Lens Correction now compute on the exact values of the document. In 32 bits, values beyond white are kept.
- **Median and Dust & Scratches** are no longer rounded to 256 levels, and Displace reads 16-bit maps in full.
- **Pattern Stamp**: its options bar fits in a 1200-pixel window again.

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

## Still computed in 8 bits

In a 16-bit, 32-bit, CMYK or Lab document, the following still go through 8 bits: the pixels they change lose precision, the others stay exact.

- External plug-ins.
- Copy and Paste, Content-Aware Scale, content-aware fill and patterns.
- The stamp, healing, Patch, Content-Aware Move, Remove, history brush, Smudge, Blur, Sharpen, Dodge, Burn, Sponge, Mixer Brush, Color Replacement and Background Eraser tools.
- Layer › Matting, rasterized type and shapes, Smart Object contents, and the shape of layer effects.
- Selections, and the display of multichannel images.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.10.1/todo.md) (in French).

## Français

Imagine 0.10.1 corrige la peinture et les filtres après une conversion en CMJN, et calcule les filtres dans le mode et la profondeur du document.

- **Windows (installateur)** : `Imagine-0.10.1-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.10.1-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.10.1-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Corrigé : le CMJN après une conversion**. Après Image › Mode › Couleurs CMJN, l'encre noire et la transparence reprenaient leurs anciennes valeurs à chaque modification : peindre ou filtrer un calque transparent n'avait aucun effet. Si vous avez travaillé ainsi avec la 0.10.0, vérifiez la couche noire de vos images.
- **Filtres en 16 et 32 bits, CMJN, Lab et niveaux de gris** : le menu Filtre, la Galerie de filtres, la Galerie d'effets de flou, Fluidité et Correction de l'objectif calculent sur les valeurs exactes du document. En 32 bits, les valeurs au-delà du blanc sont gardées.
- **Médiane et Antipoussière** ne sont plus arrondis à 256 niveaux, et Dispersion lit les cartes 16 bits en entier.
- **Tampon de motif** : sa barre d'options tient de nouveau dans une fenêtre de 1200 pixels.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

### Encore calculé en 8 bits

Dans un document 16 bits, 32 bits, CMJN ou Lab, ce qui suit passe encore par 8 bits : les pixels changés perdent en précision, les autres restent exacts.

- Les modules externes.
- Copier et Coller, Échelle basée sur le contenu, remplissage d'après le contenu et motifs.
- Les outils tampons, correcteurs, Pièce, Déplacement selon le contenu, Suppression, formes d'historique, Doigt, Goutte d'eau, Netteté, Densité, Éponge, Pinceau mélangeur, Remplacement de couleur et Gomme d'arrière-plan.
- Les commandes Calque › Cache, les textes et formes pixellisés, le contenu des objets dynamiques et la forme des effets de calque.
- Les sélections et l'affichage des images multicouches.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.10.1/todo.md).

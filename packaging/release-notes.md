Imagine 0.4.0 adds the Layer Comps, Character Styles and Paragraph Styles panels, exports artboards to files and PDF, and makes large layer styles fast.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.4.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps.
- **Windows (portable)**: `Imagine-0.4.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.4.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.4.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Filter › Plug-ins › Install Plug-in…
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Layer Comps panel** (Window › Layer Comps): saves the visibility, position and appearance of the layers, and applies, updates, steps through and deletes comps.
  - Last Document State returns to the document as it was before a comp was applied.
  - A warning icon marks a comp whose layers are missing.
  - File › Export › Layer Comps to Files… writes one image per comp.
- **Character Styles and Paragraph Styles panels**: create a style from the type settings, apply it to text layers, see overrides ("+"), clear them, redefine the style, edit its options, and delete it. The styles are saved in the document.
  - Type › Save Default Type Styles and Load Default Type Styles keep a set of styles for new documents.
- **Artboard export**:
  - File › Export › Artboards to Files… writes one image per artboard, with the background or overlapping areas if wanted, and the artboard name in a border.
  - File › Export › Artboards to PDF… writes one PDF with one page per artboard, or one PDF per artboard, with ZIP or JPEG encoding.
  - View › Fit Artboard on Screen, View › Show › Artboard Guides, and View › Clear Selected Artboard Guides.
- **Faster layer styles**: a large Drop Shadow, Outer Glow or Stroke on a large layer no longer freezes the window. The effects are computed once per layer instead of once per tile (about 18 times faster).

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.4.0/todo.md) (in French).

## Français

Imagine 0.4.0 ajoute les panneaux Compositions de calques, Styles de caractères et Styles de paragraphes, exporte les plans de travail en fichiers et en PDF, et rend rapides les grands styles de calque.

- **Windows (installateur)** : `Imagine-0.4.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées.
- **Windows (portable)** : `Imagine-0.4.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.4.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Filtre › Modules externes › Installer un module externe…
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Panneau Compositions de calques** (Fenêtre › Compositions de calques) : garde la visibilité, la position et l'aspect des calques ; applique, met à jour, parcourt et supprime les compositions.
  - Dernier état du document revient au document tel qu'il était avant l'application d'une composition.
  - Une icône d'avertissement signale une composition dont des calques manquent.
  - Fichier › Exportation › Compositions de calques vers fichiers… écrit une image par composition.
- **Panneaux Styles de caractères et Styles de paragraphes** : créer un style d'après les réglages du texte, l'appliquer aux calques de texte, voir les remplacements (« + »), les effacer, redéfinir le style, modifier ses options, le supprimer. Les styles sont enregistrés dans le document.
  - Texte › Enregistrer les styles de texte par défaut et Charger les styles de texte par défaut gardent des styles pour les nouveaux documents.
- **Export des plans de travail** :
  - Fichier › Exportation › Plans de travail vers fichiers… écrit une image par plan, avec l'arrière-plan ou les zones de chevauchement si on le veut, et le nom du plan dans une bordure.
  - Fichier › Exportation › Plans de travail vers PDF… écrit un PDF d'une page par plan, ou un PDF par plan, en codage ZIP ou JPEG.
  - Affichage › Ajuster le plan de travail à l'écran, Affichage › Afficher › Repères de plan de travail, et Affichage › Effacer les repères du plan de travail sélectionné.
- **Styles de calque plus rapides** : une grande ombre portée, lueur externe ou un grand contour sur un grand calque ne fige plus la fenêtre. Les effets sont calculés une fois par calque au lieu d'une fois par tuile (environ 18 fois plus vite).

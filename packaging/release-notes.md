Imagine 0.11.0 computes retouching tools, type, smart objects and plug-ins on the document's exact values, and follows PhotoCraft's latest changes to tools, layers, type and windows.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.11.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.11.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.11.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.11.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Exact values everywhere**: in 16-bit, 32-bit, CMYK and Lab documents, the retouching tools, Copy and Paste, Content-Aware Scale, matting, patterns, type, shapes, Smart Objects and WebAssembly plug-ins now work on the document's own values. Only Filter Factory filters still go through 8 bits.
- **Tools**: Gradient Method (Perceptual, Linear, Classic, Smooth, Stripes), Magic Eraser and Background Eraser refinements, eraser and Paint Bucket in Indexed Color, wet Mixer Brush, Red Eye next to flash-lit skin, HDR Toning highlights.
- **Layers**: Copy keeps the transparent margin of a rectangular selection; Convert to Smart Object keeps opacity and blending mode inside; Convert to Layers asks whether to keep the transform; Fill Behind; smoother Layers panel thumbnails.
- **Type**: Paste Without Formatting, Paste Text Attributes, Show Alternates for Selection, Manage Missing Fonts face by face, Roman characters turned in vertical type, first-line indent in centered point text.
- **Interface**: hover layer bounds drawn 1 pixel wide on the layer's edge, with the hovered Layers row tinted and their colors in Preferences; the Free Transform right-click menu in Photoshop's order, with Place and Cancel on an embedded Smart Object; 2-up to 6-up layouts place documents as Photoshop does; Image Processor TIFF files flattened on white.
- **Menus** follow PhotoCraft's catalogue, with the commands not yet available shown greyed in place.

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.11.0/todo.md) (in French).

## Français

Imagine 0.11.0 calcule les outils de retouche, le texte, les objets dynamiques et les modules externes sur les valeurs exactes du document, et suit les derniers changements de PhotoCraft pour les outils, les calques, le texte et les fenêtres.

- **Windows (installateur)** : `Imagine-0.11.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.11.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.11.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Valeurs exactes partout** : dans les documents 16 bits, 32 bits, CMJN et Lab, les outils de retouche, Copier et Coller, Échelle basée sur le contenu, les commandes Cache, les motifs, le texte, les formes, les objets dynamiques et les modules WebAssembly travaillent sur les valeurs du document. Seuls les filtres Filter Factory passent encore par 8 bits.
- **Outils** : Méthode de l'outil Dégradé (Perceptuelle, Linéaire, Classique, Lisse, Bandes), Gomme magique et Gomme d'arrière-plan affinées, gomme et Pot de peinture en Couleurs indexées, Pinceau mélangeur humide, Œil rouge près d'une peau éclairée au flash, tons clairs de Virage HDR.
- **Calques** : Copier garde la marge transparente d'une sélection rectangulaire ; Convertir en objet dynamique garde l'opacité et le mode à l'intérieur ; Convertir en calques demande s'il faut garder la transformation ; Remplir derrière ; vignettes du panneau Calques plus lisses.
- **Texte** : Coller sans mise en forme, Coller les attributs de texte, Afficher les variantes pour la sélection, Gérer les polices manquantes face par face, caractères romains tournés dans le texte vertical, retrait de première ligne du texte de point centré.
- **Interface** : limites du calque au survol tracées sur 1 pixel au bord du calque, ligne du panneau Calques teintée, couleurs réglables dans les Préférences ; menu du clic droit de la transformation manuelle dans l'ordre de Photoshop, avec Placer et Annuler sur un objet dynamique incorporé ; les dispositions de 2 à 6 vues placent les documents comme Photoshop ; TIFF du Processeur d'images aplatis sur du blanc.
- **Menus** : ils suivent le catalogue de PhotoCraft ; les commandes pas encore faites sont présentes et grisées.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.11.0/todo.md).

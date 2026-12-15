Imagine 0.5.0 adds Smart Objects and Smart Filters, the Actions panel and batch processing, and checks for updates on Windows.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.5.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps.
- **Windows (portable)**: `Imagine-0.5.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.5.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.5.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Filter › Plug-ins › Install Plug-in…
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Updates on Windows**: Imagine checks GitHub for a new version once a day (Help › Check for Updates…). "Install" downloads it, checks its SHA-256 checksum, installs it and restarts Imagine. Version 0.4.0 does not have this yet: install 0.5.0 by hand one last time.
- **Smart Objects**, embedded or linked: Layer › Smart Objects (convert, New Smart Object via Copy, Edit Contents in its own tab, Replace and Export Contents, Relink, Update Modified Content, Embed, Convert to Linked, Convert to Layers, Reset Transform, Stack Mode), File › Open as Smart Object, Place Embedded and Place Linked.
  - Transforms are lossless: the object is always resampled from its contents.
  - Copies share their contents; a linked file that changed is updated when you come back to Imagine.
- **Smart Filters**: a Filter menu command applied to a Smart Object becomes a smart filter, redone at each render.
  - Each filter keeps its settings; double-click it in the Layers panel to edit it, or its icon for its Blending Options.
  - Filter mask, Layer › Smart Filter commands, and Filter › Last Filter.
- **Actions panel** (Window › Actions): records menu commands with their dialog settings and plays them back, with function keys, Button Mode, stops and playback options.
- **Batch processing**: File › Automate › Batch… plays an action on a folder or the open files and saves the results with file naming rules; the Image Processor can run an action.
- **Type contextual task bar**: a floating bar under the text being typed (font, size, color, alignment, warp).
- **Layer menu**: Mask All Objects and Layer Content Options….
- **About box**: video acceleration (graphics API and card), links to the project and to PhotoCraft; the butterfly flaps its wings.
- **Fixes**: tooltips are readable whatever the desktop theme, and layer style previews no longer slow down with large sliders.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.5.0/todo.md) (in French).

## Français

Imagine 0.5.0 ajoute les objets dynamiques et les filtres dynamiques, le panneau Actions et le traitement par lots, et cherche ses mises à jour sous Windows.

- **Windows (installateur)** : `Imagine-0.5.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées.
- **Windows (portable)** : `Imagine-0.5.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.5.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Filtre › Modules externes › Installer un module externe…
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Mises à jour sous Windows** : Imagine cherche une nouvelle version sur GitHub une fois par jour (Aide › Rechercher les mises à jour…). « Installer » la télécharge, vérifie son empreinte SHA-256, l'installe et redémarre Imagine. La version 0.4.0 n'a pas encore ce système : installer la 0.5.0 à la main une dernière fois.
- **Objets dynamiques**, incorporés ou liés : Calque › Objets dynamiques (convertir, Nouvel objet dynamique par Copier, Modifier le contenu dans son propre onglet, Remplacer et Exporter le contenu, Rééditer le lien, Mettre à jour le contenu modifié, Incorporer, Convertir en objet lié, Convertir en calques, Réinitialiser la transformation, Mode d'empilement), Fichier › Ouvrir en tant qu'objet dynamique, Importer et incorporer, Importer et lier.
  - Transformations sans perte : l'objet est toujours recalculé depuis son contenu.
  - Les copies partagent leur contenu ; un fichier lié modifié est mis à jour au retour dans Imagine.
- **Filtres dynamiques** : une commande du menu Filtre appliquée à un objet dynamique devient un filtre dynamique, refait à chaque rendu.
  - Chaque filtre garde ses réglages ; double-clic dans le panneau Calques pour le modifier, ou sur son icône pour ses options de fusion.
  - Masque filtrant, commandes de Calque › Filtre dynamique et Filtre › Dernier filtre.
- **Panneau Actions** (Fenêtre › Actions) : enregistre les commandes de menu avec les réglages de leurs boîtes et les rejoue, avec touches de fonction, mode Bouton, points d'arrêt et options d'exécution.
- **Traitement par lots** : Fichier › Automatisation › Traitement par lots… joue une action sur un dossier ou sur les fichiers ouverts et enregistre les résultats selon des règles de dénomination ; le Processeur d'images peut exécuter une action.
- **Barre des tâches contextuelle du texte** : une barre flottante sous le texte en cours de saisie (police, corps, couleur, alignement, déformation).
- **Menu Calque** : Masquer tous les objets et Options de contenu de calque….
- **Boîte « A propos »** : accélération vidéo (interface graphique et carte), liens vers le projet et vers PhotoCraft ; le papillon bat des ailes.
- **Corrections** : les bulles d'aide sont lisibles quel que soit le thème du bureau, et l'aperçu des styles de calque ne ralentit plus avec de grandes valeurs.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.5.0/todo.md).

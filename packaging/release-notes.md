Imagine 0.14.0 brings Select and Mask, the Content-Aware Fill workspace, Match Font, variables and data sets, spell checking and new type settings, following PhotoCraft's latest changes.

[Version française plus bas](#français)

## Downloads

- **Windows (installer)**: `Imagine-0.14.0-windows-x64-setup.exe`. It installs for the current user without administrator rights, adds Start menu and desktop shortcuts, and can be uninstalled from Installed apps. Imagine 0.5.0 and later on Windows offer this version by themselves (Help › Check for Updates…).
- **Windows (portable)**: `Imagine-0.14.0-windows-x64.zip`. Unzip it anywhere and run `imagine.exe`.
- **Linux**: `Imagine-0.14.0-linux-x86_64.AppImage`. Run `chmod +x Imagine-0.14.0-linux-x86_64.AppImage`, then run the file.
- **Beauty retouch plug-in**: `beauty-retouch.wasm`. In Imagine, choose Plugins › Manage Plugins… or Filter › Plug-ins.
- **Arch Linux**: `packaging/arch/PKGBUILD` builds the `imagine-git` package from the repository.

## What's new

- **Select and Mask**: the workspace with its view modes, edge detection, global refinements and output settings; Layer › Matting › Color Decontaminate.
- **Content-Aware Fill**: the workspace with the Sampling Brush, the Lasso, automatic, rectangular or custom sampling, color and rotation adaptation, scale and mirror, a live preview and output to the current layer, a new layer or a duplicate.
- **Type**: Type › Match Font finds the installed fonts closest to the text in a box on the image; Edit › Check Spelling (English and German dictionaries); Type › Language Options; the Character panel's language and numerals; Japanese OpenType features and justification alternates.
- **Variables and data sets**: Image › Variables binds a layer's visibility, text or pixels to data sets; Image › Apply Data Set (with preview); File › Import › Variable Data Sets (CSV or tab-separated); File › Export › Data Sets as Files (one PSD per set).
- **And more**: Image › Trap; View › Show › Pattern Preview tile bounds.

PSD support has not been tried in Photoshop itself: keep a copy of your original files.

Known gaps are listed in [todo.md](https://github.com/Antidote1911/imagine/blob/v0.14.0/todo.md) (in French).

## Français

Imagine 0.14.0 apporte Sélectionner et masquer, l'espace de travail Remplissage d'après le contenu, la Correspondance de police, les variables et ensembles de données, la vérification orthographique et de nouveaux réglages de texte, en suivant les derniers changements de PhotoCraft.

- **Windows (installateur)** : `Imagine-0.14.0-windows-x64-setup.exe`. Il installe Imagine pour l'utilisateur, sans droits d'administrateur. Il ajoute un raccourci dans le menu Démarrer et un sur le bureau. On le désinstalle depuis Applications installées. Imagine 0.5.0 et suivants sous Windows proposent eux-mêmes cette version (Aide › Rechercher les mises à jour…).
- **Windows (portable)** : `Imagine-0.14.0-windows-x64.zip`. Le décompresser où l'on veut, puis lancer `imagine.exe`.
- **Linux** : `Imagine-0.14.0-linux-x86_64.AppImage`. Le rendre exécutable (`chmod +x`), puis le lancer.
- **Module Retouche beauté** : `beauty-retouch.wasm`. Dans Imagine, Modules externes › Gérer les modules externes… ou Filtre › Modules externes.
- **Arch Linux** : `packaging/arch/PKGBUILD` construit le paquet `imagine-git` depuis le dépôt.

### Nouveautés

- **Sélectionner et masquer** : l'espace de travail avec ses modes d'affichage, la détection des contours, les améliorations globales et les paramètres de sortie ; Calque › Cache › Décontamination des couleurs.
- **Remplissage d'après le contenu** : l'espace de travail avec la Brosse d'échantillonnage, le Lasso, la zone d'échantillonnage automatique, rectangulaire ou personnalisée, l'adaptation des couleurs et de la rotation, la mise à l'échelle et le miroir, un aperçu en direct et la sortie vers le calque actif, un nouveau calque ou une copie.
- **Texte** : Texte › Correspondance de police trouve les polices installées les plus proches du texte d'une boîte posée sur l'image ; Édition › Orthographe (dictionnaires anglais et allemand) ; Texte › Options de langue ; langue et chiffres du panneau Caractère ; fonctions OpenType japonaises et variantes de justification.
- **Variables et ensembles de données** : Image › Variables lie la visibilité, le texte ou les pixels d'un calque à des ensembles de données ; Image › Appliquer l'ensemble de données (avec aperçu) ; Fichier › Importation › Ensembles de données variables (CSV ou tabulations) ; Fichier › Exportation › Ensembles de données sous forme de fichiers (un PSD par ensemble).
- **Et aussi** : Image › Recouvrement ; Affichage › Afficher › Limites des carreaux de l'aperçu du motif.

Les PSD n'ont pas été essayés dans Photoshop lui-même : gardez une copie de vos fichiers d'origine.

Les écarts connus sont listés dans [todo.md](https://github.com/Antidote1911/imagine/blob/v0.14.0/todo.md).

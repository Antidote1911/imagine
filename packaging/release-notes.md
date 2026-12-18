Imagine 0.16.0 adds editable mockups, rounded corners for path-based shapes and a way to save all open documents at once.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.16.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.16.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.16.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.16.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.16.0/packaging/arch/PKGBUILD).

## What's new

- **Mockups.** Select a photo and the artwork above it, then right-click in Layers and choose Convert to Mockup. The artwork follows the folds, lighting and texture of the photo. Save as `.imagine` to keep the settings editable.
- **Shape layers.** Layer › Round Corners… previews the radius on straight and curved segments across selected shapes. You can undo the whole change in one step. Live shapes keep their own controls in Properties.
- **Documents.** File › Save All saves each modified document once and reports anything left unsaved. In History, choose a state to open as a new document without losing the original's redo history.
- **Layers.** Use Alt + [ or ] to move through layers and add Shift to extend the selection. Drop layers into empty or collapsed groups. Isolate Layers keeps a separate selection for each document.
- **Smart Objects.** Change interpolation in Properties and render the placement again from its source.
- **PSD and PSB.** Saving an unchanged layered file can preserve its original merged image. Unicode path names survive a round trip, and Imagine reports oversized RLE rows while recovering their pixels.
- **Measurements and display.** The Measurement Log uses the document's native precision. This release also fixes a startup issue with Show All and Show None.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.16.0/todo.md) (in French).

## Français

Imagine 0.16.0 permet de créer des maquettes modifiables, d'arrondir les angles de formes tracées et d'enregistrer tous les documents ouverts en une seule fois.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.16.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.16.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.16.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.16.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.16.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Maquettes.** Sélectionnez une photo et l'illustration placée au-dessus, puis choisissez Convertir en maquette par clic droit dans Calques. L'illustration épouse les plis, la lumière et la texture de la photo. Enregistrez en `.imagine` pour garder les réglages modifiables.
- **Calques de forme.** Calque › Arrondir les angles… affiche un aperçu du rayon sur les droites et les courbes des formes sélectionnées. Une seule annulation rétablit tous les tracés. Les formes dynamiques gardent leurs propres réglages dans Propriétés.
- **Documents.** Fichier › Tout enregistrer traite une fois chaque document modifié et signale ceux qui restent à enregistrer. Dans Historique, ouvrez une copie à l'état choisi sans perdre la possibilité de rétablir les modifications de l'original.
- **Calques.** Parcourez la pile avec Alt + [ ou ] et étendez la sélection avec Maj. Déposez des calques dans un groupe vide ou fermé. Isoler les calques garde une sélection par document.
- **Objets dynamiques.** Changez l'interpolation dans Propriétés pour recalculer le placement depuis le contenu d'origine.
- **PSD et PSB.** Un réenregistrement sans modification peut conserver l'image fusionnée d'origine. Les noms Unicode des tracés sont préservés. Imagine signale les rangées RLE trop longues et récupère leurs pixels.
- **Mesures et affichage.** Le journal des mesures utilise la précision du document. Cette version corrige aussi une erreur au démarrage liée aux commandes Tout et Aucun du menu Affichage.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.16.0/todo.md).

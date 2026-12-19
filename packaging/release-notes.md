Imagine 0.18.0 opens on a new Home screen, where you can create a document, open a file or pick up a recent one, and redesigns the About box.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.18.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.18.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.18.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.18.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.18.0/packaging/arch/PKGBUILD).

## What's new

- **Home screen.** Imagine opens on a Home screen where you can create a document, open a file or drop an image. Recent files are shown in a grid or a list with thumbnails. You can sort them by last opened, name or creation date. Right-click a file to open its folder or remove it from the list without deleting it.
- **Back to Home.** Click the house button in the options bar or choose Window › Home without closing your documents. Press Esc to return to the editor. In Edit › Preferences, General controls when Home appears and Interface can hide recent files.
- **Gradients panel.** Double-click a name or press F2 to rename a gradient, group or subgroup. Delete asks for confirmation. Export a whole group with its folders from the panel menu. Empty folders are kept.
- **About Imagine.** Help › About Imagine has been redesigned around the animated butterfly. Tabs show an overview with graphics rendering and the graphics card, system information, credits and license texts. Copy information puts these details on the clipboard for bug reports.
- **Adjustment layers.** In Properties, the clipping button uses the same arrow as the Layers panel. Its tooltip now states whether the adjustment changes only the layer below or all layers below.
- **Fixes.** On systems that use a decimal comma, frames with a fractional stroke width are kept as frames when reopening PSD and PSB files. Decimal values in FITS and PFM headers are read correctly. This release also fixes a crash when restoring a layout with floating panels before leaving Home.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.18.0/todo.md) (in French).

## Français

Imagine 0.18.0 s'ouvre sur un nouvel écran d'accueil pour créer un document, ouvrir un fichier ou reprendre un fichier récent, et refait la boîte À propos.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.18.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.18.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.18.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.18.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.18.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Écran d'accueil.** Imagine s'ouvre sur un écran d'accueil pour créer un document, ouvrir un fichier ou déposer une image. Les fichiers récents s'affichent en grille ou en liste avec leurs vignettes, triés par dernière ouverture, nom ou date de création. Un clic droit permet d'ouvrir le dossier ou de retirer un fichier de la liste sans le supprimer du disque.
- **Retour à l'accueil.** Le bouton en forme de maison de la barre d'options et Fenêtre › Accueil y ramènent sans fermer les documents. Échap revient à l'éditeur. Dans Edition › Préférences, la page Général règle l'affichage automatique de l'accueil et la page Interface permet d'y masquer les fichiers récents.
- **Panneau Dégradés.** Double-cliquez sur un nom ou appuyez sur F2 pour renommer un dégradé, un groupe ou un sous-groupe. La suppression demande confirmation. Le menu du panneau exporte un groupe entier avec ses dossiers. Les dossiers vides sont conservés.
- **À propos d'Imagine.** La boîte Aide › À propos d'Imagine a été refaite autour du papillon animé. Ses onglets présentent le rendu et la carte graphique, les informations système, les crédits et les textes des licences. Copier les informations place ces détails dans le presse-papiers pour signaler un problème.
- **Calques de réglage.** Dans Propriétés, le bouton d'écrêtage reprend la flèche du panneau Calques. Son info-bulle indique si le réglage modifie seulement le calque du dessous ou tous les calques du dessous.
- **Corrections.** Sur un système qui utilise la virgule décimale, les cadres dont le contour a une épaisseur décimale restent des cadres à la réouverture des fichiers PSD et PSB. Les valeurs décimales des en-têtes FITS et PFM sont lues correctement. Cette version corrige aussi un plantage à la restauration d'une disposition avec des panneaux flottants avant de quitter l'accueil.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.18.0/todo.md).

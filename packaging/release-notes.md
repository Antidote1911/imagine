Imagine 0.18.1 improves recent file previews, keeps mockups aligned while you drag them and remembers the quality of the JPEG you opened.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.18.1-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.18.1-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.18.1-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.18.1-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.18.1/packaging/arch/PKGBUILD).

## What's new

- **Home.** Recent files can now show embedded previews from Imagine documents, PSDs and PSBs. When a Photoshop file has no usable thumbnail, Imagine can use its merged image.
- **Mockups.** As you drag the artwork, folds and shading stay in place on the background. PSD and PSB copies keep the shaded artwork on its own pixel layer. Imagine warns you and protects the original file, including during batch saves. Save as `.imagine` to keep editing the mockup.
- **JPEG.** Imagine estimates quality when you open the image. Leaving the slider where it starts reuses that value, even if the original file has moved. Saving as `.imagine` keeps the estimate.
- **Interface.** Scroll the options bar to reach controls on narrow windows. The smaller About box puts both links on one line. The butterfly now folds its wings around a stationary body.

PSD compatibility has not been tested in Photoshop itself. Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.18.1/todo.md) (in French).

## Français

Imagine 0.18.1 améliore les aperçus des fichiers récents, actualise les maquettes pendant le déplacement et mémorise la qualité du JPEG ouvert.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.18.1-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.18.1-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.18.1-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.18.1-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.18.1/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Accueil.** Les fichiers récents affichent les vignettes intégrées aux documents Imagine, PSD et PSB. Si la vignette d'un fichier Photoshop manque ou est illisible, Imagine peut utiliser son image fusionnée.
- **Maquettes.** Quand vous faites glisser l'illustration, les plis et l'ombrage restent ancrés sur le fond. Dans les copies PSD et PSB, l'illustration ombrée garde son propre calque de pixels. Imagine vous avertit et protège l'original, y compris en traitement par lots. Enregistrez au format `.imagine` pour conserver les réglages de la maquette.
- **JPEG.** Imagine estime la qualité à l'ouverture. Si vous laissez le curseur à sa position initiale, Imagine réutilise cette valeur, même si vous avez déplacé l'original. Le format `.imagine` conserve cette estimation.
- **Interface.** Dans une fenêtre étroite, faites défiler la barre d'options pour accéder à toutes les commandes. La boîte À propos est plus compacte et regroupe les deux liens sur une ligne. Le papillon replie maintenant ses ailes autour du corps qui reste immobile.

La compatibilité PSD n'a pas été vérifiée dans Photoshop lui-même. Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.18.1/todo.md).

Imagine 0.42.0 keeps up with your hand: filter previews, large brushes and layer effects are much faster. It also handles pen tablets better.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.42.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.42.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.42.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.42.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.42.0/packaging/arch/PKGBUILD).

## What's new

- **Live previews** — Filters and adjustments are computed in the background, starting with the part you can see. The image follows the slider, even on large photos, then sharpens when you stop. This covers the Filter Gallery, Displace, filter layers and smart filters, including those below other layers.
- **Large brushes** — Painting, cloning, the History Brush and the retouching tools use all processor cores. In 16-bit documents, releasing the button no longer causes a pause.
- **Layer effects** — Painting on a layer with a Stroke or Bevel updates only the area you touch.
- **Pen tablets** — The eraser end selects the Eraser, and the tip returns to your previous tool. Double-taps, light taps and the barrel button work. In Preferences › Tools, turn pressure off or adjust its curve.
- **Paths** — The path of an active shape is shown but no longer selected in the Paths panel, and a saved path you selected stays selected. Merge Shape Components also works on vector masks, and asks you to close open paths first.
- **PSD files** — Saved files follow the format more strictly, and damaged files can no longer use up all your memory.

During a drag, the preview can be an approximation. At rest it shows exactly what OK gives. For a filter layer, the dialog closes once the full image is ready.

Tablet support was tested with simulated pen events only. Saved PSD files have not been opened in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.42.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.42.0/todo.md) (in French).

## Français

Imagine 0.42.0 suit votre main : aperçus des filtres, grands pinceaux et effets de calque sont bien plus rapides. Les tablettes graphiques sont aussi mieux prises en charge.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.42.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.42.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.42.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.42.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.42.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Aperçus en direct** — Les filtres et les réglages se calculent en arrière-plan, en commençant par la partie visible. L’image suit le curseur, même sur une grande photo, puis s’affine quand vous vous arrêtez. Cela vaut aussi pour la Galerie de filtres, Dispersion, les calques de filtre et les filtres dynamiques, y compris sous d’autres calques.
- **Grands pinceaux** — La peinture, la duplication, la Forme d’historique et les retouches utilisent tous les cœurs du processeur. En 16 bits, relâcher le bouton ne provoque plus de pause.
- **Effets de calque** — Peindre sur un calque à Contour ou à Biseautage ne recalcule que la zone touchée.
- **Tablettes graphiques** — Le bout gomme choisit la Gomme, et la pointe rend l’outil d’avant. Le double-clic, les touches légères et le bouton du stylet fonctionnent. Dans Préférences › Outils, désactivez la pression ou réglez sa courbe.
- **Tracés** — Le tracé d’une forme active se montre sans être choisi dans le panneau Tracés, et un tracé enregistré que vous avez choisi le reste. Fusionner les composants de forme agit aussi sur les masques vectoriels, et demande de fermer d’abord les tracés ouverts.
- **Fichiers PSD** — Les fichiers enregistrés respectent mieux le format, et un fichier abîmé ne peut plus remplir la mémoire.

Pendant un glisser, l’aperçu peut être une approximation. Au repos, il montre exactement ce que donne OK. Pour un calque de filtre, la boîte se ferme une fois l’image complète prête.

Les tablettes n’ont été essayées qu’avec des signaux simulés. Les PSD enregistrés n’ont pas été ouverts dans Photoshop, et le paquet Windows n’a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.42.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.42.0/todo.md).

Imagine 0.45.0 shows what a brush will do before you click, combines several masks on one layer, and can keep your history in the file.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.45.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.45.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.45.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.45.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.45.0/packaging/arch/PKGBUILD).

## What's new

- **Brush preview** — See the result of the next click under the pointer, with painting, healing and cloning tools. Turn it off in Preferences › Cursors.
- **Several masks per layer** — Add, subtract, intersect or exclude up to 64 masks on a layer or group.
- **Masks that follow the image** — Build a mask from brightness, hue or detail size. It updates when the image changes.
- **Linked layers** — Choose what linked layers share: pixels, position, opacity, blend mode, adjustments, filters, style or masks. Other layers update while you paint or move.
- **Displace from a layer** — Use a layer, a group or everything below as the map. The effect follows while you edit the map.
- **Blend curves** — Fade a layer with a curve, based on its own tones or those of the layers below.
- **History in the file** — Optionally save the history in an `.imagine` file, and keep several branches of your work.
- **Filter layers** — More filters work as layers with their own mask, opacity and blend mode, including Displace, Oil Paint and Reduce Noise. Lens Blur can follow a mask or an alpha channel for its depth.
- **PDF** — Export PDF/X-1a, PDF/X-3 and PDF/X-4 files with an output profile, trim and bleed. Ordinary PDFs keep the document's notes.
- **Healing** — Large repairs with the healing brushes run in the background, so you can start the next stroke right away.
- **Pencil** — The pointer outlines the exact pixels that a click will fill.
- **Text** — Hyphenation works inside ligatures and in right-to-left text. Justified lines with tabs are spaced correctly.
- **Speed** — Layers with effects, Blend If or masked adjustments only redraw the area they change.
- **Between documents** — Drag layers or selected pixels to another document with the Move tool.
- **Interface** — Tool groups open on hover, tabs shorten when space runs out, and Preferences list your scratch disks with their free space.
- **Languages** — Gujarati, Kannada, Malayalam and Odia join the partial translations. Native speakers have not reviewed them.

Some results change to match PhotoCraft. The Filter Gallery now opens only in 8-bit RGB and Grayscale, or on a mask; single effects still work elsewhere. At the same tolerance, Color Replacement and the Background Eraser may change fewer pixels. Older Brightness/Contrast layers and some smart filters may look slightly different when recalculated. In 8-bit RGB, clipped layers that are not blended as a group now apply Blend If and channel choices one by one.

Documents that use the new masks, links, curves, filter layers or saved history do not open in earlier versions of Imagine. Other documents keep the same format. A PSD receives the result of these features, and Imagine warns you when you save.

These features have not been compared with Affinity or Photoshop. Saved PSD files have not been opened in Photoshop, PDF/X files have not been checked by a print shop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.45.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.45.0/todo.md) (in French).

## Français

Imagine 0.45.0 montre l'effet du pinceau avant le clic, combine plusieurs masques sur un calque et peut garder votre historique dans le fichier.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.45.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.45.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.45.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.45.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.45.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Aperçu du pinceau** — Voyez le résultat du prochain clic sous le pointeur, avec les outils de peinture, de correction et de duplication. Il se coupe dans Préférences › Curseurs.
- **Plusieurs masques par calque** — Ajoutez, soustrayez, croisez ou excluez jusqu'à 64 masques sur un calque ou un groupe.
- **Masques qui suivent l'image** — Créez un masque d'après la luminosité, la teinte ou la finesse des détails. Il se met à jour quand l'image change.
- **Calques liés** — Choisissez ce qu'ils partagent : pixels, position, opacité, mode, réglages, filtres, style ou masques. Les autres calques se mettent à jour pendant que vous peignez ou déplacez.
- **Dispersion d'après un calque** — Prenez comme carte un calque, un groupe ou tout ce qui est dessous. L'effet suit pendant que vous modifiez la carte.
- **Courbes de fusion** — Fondez un calque selon une courbe, d'après ses tons ou ceux des calques du dessous.
- **Historique dans le fichier** — Enregistrez si vous le voulez l'historique dans un `.imagine`, et gardez plusieurs branches de votre travail.
- **Calques de filtre** — D'autres filtres s'emploient en calques, avec masque, opacité et mode, dont Dispersion, Peinture à l'huile et Réduction du bruit. Flou de l'objectif peut suivre un masque ou une couche alpha pour sa profondeur.
- **PDF** — Exportez en PDF/X-1a, PDF/X-3 et PDF/X-4 avec profil de sortie, rogne et fond perdu. Un PDF ordinaire garde les annotations du document.
- **Correcteurs** — Les grandes réparations se calculent en arrière-plan : vous pouvez commencer aussitôt le trait suivant.
- **Crayon** — Le pointeur montre le contour exact des pixels qu'un clic remplira.
- **Texte** — La césure marche dans les ligatures et de droite à gauche. Les lignes justifiées avec tabulation s'espacent correctement.
- **Vitesse** — Les calques à effets, avec « Fusionner si » ou les réglages masqués ne redessinent que la zone qu'ils changent.
- **D'un document à l'autre** — Glissez des calques ou des pixels sélectionnés vers un autre document avec l'outil Déplacement.
- **Interface** — Les groupes d'outils s'ouvrent au survol, les onglets raccourcissent quand la place manque, et les Préférences montrent vos disques de travail et leur place libre.
- **Langues** — Le gujarati, le kannada, le malayalam et l'odia rejoignent les traductions partielles. Aucune personne parlant ces langues ne les a relues.

Certains résultats changent pour suivre PhotoCraft. La Galerie de filtres ne s'ouvre plus qu'en RVB et en niveaux de gris 8 bits, ou sur un masque ; un effet seul marche encore ailleurs. À Tolérance égale, Remplacement de couleur et Gomme d'arrière-plan peuvent changer moins de pixels. D'anciens calques Luminosité/Contraste et certains filtres dynamiques peuvent changer légèrement une fois recalculés. En RVB 8 bits, des calques écrêtés qui ne sont pas fondus en groupe appliquent maintenant un à un « Fusionner si » et le choix des couches.

Un document qui emploie les nouveaux masques, liens, courbes, calques de filtre ou un historique enregistré ne s'ouvre pas dans les versions précédentes d'Imagine. Les autres gardent le même format. Un PSD reçoit le résultat de ces fonctions, et Imagine vous avertit à l'enregistrement.

Ces fonctions n'ont pas été comparées à Affinity ni à Photoshop. Les PSD enregistrés n'ont pas été ouverts dans Photoshop, les PDF/X n'ont pas été contrôlés par un imprimeur, et le paquet Windows n'a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.45.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.45.0/todo.md).

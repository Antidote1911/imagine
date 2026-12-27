Imagine 0.46.0 imports far more of your Affinity documents, keeps separate colors for images and masks, and brings many brushes, filters and tools closer to PhotoCraft.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.46.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.46.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.46.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.46.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.46.0/packaging/arch/PKGBUILD).

## What's new

- **Affinity files** — Documents open in their own color mode and depth: RGB, Grayscale, CMYK or Lab, in 8, 16 or 32 bits. Layer effects, common adjustments, Gaussian blur, noise, transparency gradients, tables, master pages, page numbers, paragraph formatting and text on a path are now imported.
- **Separate colors** — The image, masks or alpha channels, and Quick Mask each keep their own foreground and background colors.
- **Exact colors** — Lab and CMYK colors picked by value are written as they are by Fill, and come back the next time you start Imagine.
- **Tools** — Magic Wand, Paint Bucket, Mixer Brush, Dodge, Burn, Color Replacement, Background Eraser and Magnetic Lasso follow PhotoCraft more closely.
- **Escape while painting** — Escape cancels most strokes. With the mouse, the Pencil, a Brush or Eraser that does not build up, the History Brush and a few other tools keep the paint already applied.
- **Color mode changes** — Imagine asks before a change to CMYK, Lab or 32 bits drops adjustment layers.
- **Channels** — Alpha channels, spot colors and Quick Mask follow image resizing, cropping, rotation and flipping. In Multichannel documents, you can paint and filter all targeted inks together.
- **Hyphenation** — Set the limits for each paragraph from the Paragraph panel menu.
- **Zoom** — From 0.1% to 12,800%, with Photoshop's steps.
- **Shortcuts** — Change the blend mode of a tool or layer with Shift and + or −, or Shift+Alt and a letter.
- **Files dropped on an artboard** — They land in the center of the active artboard.
- **Video** — Click the frame rate in the Timeline panel to change it.
- **Interface** — Choose the canvas color and border for each screen mode and for artboards. Home keeps the thumbnails of recent files.
- **Speed** — Slow Image menu commands run in the background with a progress box. Knockouts and masked filters only redraw the area they change.

Some results change to match PhotoCraft. These smart filters and filter layers may look different when recalculated: High Pass, NTSC Colors, Smart Blur, Extrude, Wave, Ocean Ripple, Clouds, Spin Blur, Smudge Stick, Maximum, Minimum, Lens Correction and Tree. Shadows with their own angle now turn with the image. In justified text, a last line with tabs is spaced differently. A Bevel with its Contour enabled now follows its Range setting. At the same settings, the Mixer Brush gives other colors, and the Magic Wand, Dodge and Burn may change other pixels.

The `.imagine` format stays compatible with version 0.45.0.

Affinity import follows public sample files. Tables, master pages, text outlines and embedded CMYK profiles have not been tried with real documents. Saved PSD files have not been opened in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.46.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.46.0/todo.md) (in French).

## Français

Imagine 0.46.0 reprend bien plus d'éléments de vos documents Affinity, garde des couleurs séparées pour l'image et les masques, et rapproche de PhotoCraft beaucoup de pinceaux, de filtres et d'outils.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.46.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.46.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.46.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.46.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.46.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Fichiers Affinity** — Un document s'ouvre dans son mode et sa profondeur : RVB, niveaux de gris, CMJN ou Lab, en 8, 16 ou 32 bits. Les effets de calque, les réglages courants, le flou gaussien, le bruit, les dégradés de transparence, les tableaux, les pages maîtresses, les numéros de page, la mise en forme des paragraphes et le texte sur un tracé sont maintenant repris.
- **Couleurs séparées** — L'image, les masques ou couches alpha, et le mode Masque gardent chacun leurs couleurs de premier plan et d'arrière-plan.
- **Couleurs exactes** — Une couleur Lab ou CMJN choisie par ses valeurs est écrite telle quelle par Remplir, et revient au prochain démarrage.
- **Outils** — Baguette magique, Pot de peinture, Pinceau mélangeur, Densité, Remplacement de couleur, Gomme d'arrière-plan et Lasso magnétique suivent PhotoCraft de plus près.
- **Échap pendant un trait** — Échap annule la plupart des traits. À la souris, le Crayon, un Pinceau ou une Gomme sans accumulation, la Forme d'historique et quelques autres outils gardent la peinture déjà posée.
- **Changement de mode** — Imagine demande avant qu'un passage en CMJN, Lab ou 32 bits supprime des calques de réglage.
- **Couches** — Les couches alpha, les tons directs et le mode Masque suivent la taille, le recadrage, la rotation et la symétrie de l'image. En Multicouche, vous pouvez peindre et filtrer ensemble toutes les encres ciblées.
- **Césure** — Réglez ses limites pour chaque paragraphe dans le menu du panneau Paragraphe.
- **Zoom** — De 0,1 % à 12 800 %, avec les paliers de Photoshop.
- **Raccourcis** — Changez le mode de fusion d'un outil ou d'un calque avec Maj et + ou −, ou Maj+Alt et une lettre.
- **Fichiers déposés sur un plan de travail** — Ils arrivent au centre du plan actif.
- **Vidéo** — Cliquez sur la cadence dans le panneau Montage pour la changer.
- **Interface** — Choisissez la couleur et la bordure du canevas pour chaque mode d'affichage et pour les plans de travail. L'accueil garde les vignettes des fichiers récents.
- **Vitesse** — Les commandes lentes du menu Image tournent en arrière-plan, avec une boîte de progression. Les défonces et les filtres masqués ne redessinent que la zone qu'ils changent.

Certains résultats changent pour suivre PhotoCraft. Ces filtres dynamiques et calques de filtre peuvent changer d'aspect une fois recalculés : Passe-haut, Couleurs NTSC, Flou optimisé, Extrusion, Onde, Ondulation océanique, Nuages, Flou de rotation, Etalement, Maximum, Minimum, Correction de l'objectif et Arbre. Les ombres qui ont leur propre angle tournent maintenant avec l'image. Dans un texte justifié, une dernière ligne avec tabulation s'espace autrement. Un Biseautage dont la case Contour est cochée suit maintenant son réglage Étendue. À réglages égaux, le Pinceau mélangeur donne d'autres couleurs, et Baguette magique et Densité peuvent changer d'autres pixels.

Le format `.imagine` reste compatible avec la version 0.45.0.

L'importation Affinity s'appuie sur des fichiers d'exemple publics. Les tableaux, les pages maîtresses, les contours de texte et les profils CMJN incorporés n'ont pas été essayés avec de vrais documents. Les PSD enregistrés n'ont pas été ouverts dans Photoshop, et le paquet Windows n'a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.46.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.46.0/todo.md).

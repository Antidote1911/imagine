Imagine 0.28.0 improves Filter Gallery rendering and PSD and PSB compatibility, and opens large sequential JPEGs with less memory.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.28.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.28.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.28.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.28.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.28.0/packaging/arch/PKGBUILD).

## What's new

- **Filter Gallery** improves Chrome, all three Halftone Pattern options, Charcoal, Plaster, Stamp, Bas Relief and Colored Pencil. Editing a Bas Relief Smart Filter now saves the light direction Photoshop expects.
- **PSD and PSB** rendering is closer to Photoshop for vector mask density, drop shadows and wide strokes. Fine textures and high-contrast edges can still differ after recalculation.
- **Large JPEGs** can open in strips. On a 6,000 × 4,000 sequential JPEG under Linux, peak memory during loading fell from 331 to 155 MiB with identical decoded pixels. Progressive JPEGs still use the standard reader.
- **Photo editing** improves alignment in Merge to HDR Pro, preserves image sources when Photomerge cannot align them, and keeps detail when Match Color uses a nearly uniform source.
- **Layers and brushes** place new groups more consistently and can create a pixel layer automatically when you paint on text or a Smart Object. Undo removes the new layer with the stroke.
- This release also fixes document window cleanup, Burn tool buildup and Black & White on empty RGB layers.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.28.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.28.0/todo.md) (in French).

## Français

Imagine 0.28.0 améliore le rendu de la Galerie de filtres et les échanges PSD et PSB avec Photoshop. L’ouverture des grands JPEG séquentiels demande moins de mémoire.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.28.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.28.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.28.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.28.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.28.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Galerie de filtres**. Le rendu progresse pour Chrome, les trois motifs de demi-teintes, Fusain, Plâtre, Tampon, Bas-relief et Crayon de couleur. Après modification d’un Bas-relief dynamique, Photoshop retrouve la direction de lumière choisie.
- **PSD et PSB**. Le rendu de la densité des masques vectoriels, des ombres portées et des contours larges se rapproche de Photoshop. Les textures fines et les transitions très contrastées peuvent encore différer après recalcul.
- **Grands JPEG**. La lecture par bandes d’un JPEG séquentiel de 6 000 × 4 000 pixels sous Linux a ramené le pic de mémoire de 331 à 155 Mio, à pixels identiques. Les JPEG progressifs gardent leur lecteur habituel.
- **Photographie**. Fusion HDR Pro améliore l’alignement. Photomerge préserve les images sources si l’alignement échoue. Correspondance de la couleur préserve les détails avec une source presque uniforme.
- **Calques et pinceaux**. Le placement des nouveaux groupes est plus prévisible. Une préférence permet de créer un calque de pixels au premier trait sur un texte ou un objet dynamique. Annuler le trait retire aussi ce calque.
- Cette version corrige également la fermeture des fenêtres de documents, l’accumulation de l’effet de Densité + et le comportement de Noir et blanc sur les calques RVB vides.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.28.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.28.0/todo.md).

Imagine 0.43.0 recovers your work after a crash, handles very large files with far less memory, and prints with color management.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.43.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.43.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.43.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.43.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.43.0/packaging/arch/PKGBUILD).

## What's new

- **Crash recovery** — Modified documents are copied every 10 minutes, in the background, and come back at the next launch. See Preferences › File Handling.
- **Very large files** — PSD, PSB, TIFF, PNG, JPEG and `.imagine` files are read and written in bands instead of whole copies. TIFF files over 4 GB are saved as BigTIFF. When memory runs low, old history states move to a scratch disk.
- **Printing and PDF** — Let Imagine or the printer manage colors, with a printer profile and separations in the preview. PDF files keep the document's color mode, ICC profile and spot colors.
- **Smart filters** — Liquify, Adaptive Wide Angle, Flame, Picture Frame and Tree can be edited again with a double-click. Painting on a filter mask updates the image live.
- **Blur Gallery** — New bokeh and grain settings.
- **Search (Ctrl+F)** — Finds panels, brushes, gradients, patterns, styles, swatches and tool presets, and remembers your last commands. Find and Replace shows the match on the image.
- **Text** — Clicking in warped text hits the letter you see. Text on a path has marks you can move with the arrow keys.
- **Shapes** — Merging shapes keeps exact curves with few points. The Contextual Task Bar appears for every kind of shape.
- **PhotoCraft rules** — Many changes follow the latest PhotoCraft: duplicate a layer into an artboard or a channel into another document, hide the crop frame after Esc or Enter, and set column units. Dust & Scratches and Contract give slightly different results.

The bokeh and grain formulas are Imagine's own and were not compared with Photoshop. A PSD does not keep the five new smart filters: Imagine warns you.

Printing was not tried on a real printer. Saved PSD, BigTIFF and `.atn` files have not been opened in Photoshop. The Windows package has not been opened by hand, and crash recovery was tested on Linux only.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.43.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.43.0/todo.md) (in French).

## Français

Imagine 0.43.0 retrouve votre travail après un plantage, ouvre de très grands fichiers avec bien moins de mémoire et gère les couleurs à l'impression.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.43.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.43.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.43.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.43.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.43.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Récupération après un plantage** — Les documents modifiés sont copiés toutes les 10 minutes, en arrière-plan, et reviennent au lancement suivant. Voir Préférences › Gestion des fichiers.
- **Très grands fichiers** — Les PSD, PSB, TIFF, PNG, JPEG et `.imagine` se lisent et s'écrivent par bandes, sans copie entière en mémoire. Un TIFF de plus de 4 Go s'enregistre en BigTIFF. Quand la mémoire manque, les anciens états de l'historique passent sur un disque de travail.
- **Impression et PDF** — Laissez Imagine ou l'imprimante gérer les couleurs, avec le profil de l'imprimante et les séparations dans l'aperçu. Les PDF gardent le mode de couleur, le profil ICC et les tons directs du document.
- **Filtres dynamiques** — Fluidité, Grand-angle adaptatif, Flamme, Cadre photo et Arbre se modifient à nouveau d'un double-clic. Peindre sur un masque de filtre met l'image à jour en direct.
- **Galerie d'effets de flou** — Nouveaux réglages de bokeh et de grain.
- **Rechercher (Ctrl+F)** — Trouve aussi les panneaux, pinceaux, dégradés, motifs, styles, couleurs du Nuancier et outils prédéfinis, et retient vos dernières commandes. Rechercher et remplacer montre l'occurrence sur l'image.
- **Texte** — Dans un texte déformé, le clic vise la lettre que vous voyez. Un texte sur un tracé a des repères que les flèches déplacent.
- **Formes** — La fusion garde des courbes exactes avec peu de points. La barre des tâches contextuelle s'affiche pour toutes les formes.
- **Règles de PhotoCraft** — De nombreux changements suivent le dernier PhotoCraft : dupliquer un calque dans un plan de travail ou une couche dans un autre document, cadre de recadrage caché après Échap ou Entrée, unités des colonnes. Antipoussière et Contracter donnent un résultat un peu différent.

Les formules du bokeh et du grain sont propres à Imagine et n'ont pas été comparées à Photoshop. Un PSD ne garde pas les cinq nouveaux filtres dynamiques : Imagine vous prévient.

L'impression n'a pas été essayée sur une vraie imprimante. Les fichiers PSD, BigTIFF et `.atn` enregistrés n'ont pas été ouverts dans Photoshop. Le paquet Windows n'a pas été ouvert à la main, et la récupération n'a été essayée que sous Linux.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.43.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.43.0/todo.md).

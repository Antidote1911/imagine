Imagine 0.48.0 stops Save from overwriting some raw photos, closes a gap in remote control, adds camera defaults for raw photos, font search and list buttons, and brings hundreds of tools, dialogs and files closer to PhotoCraft and Photoshop.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.48.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.48.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.48.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.48.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.48.0/packaging/arch/PKGBUILD).

## What's new

- **Raw photos are never overwritten** — Save replaced a raw photo whose name ended in `.tif` or `.png`, for example `photo.tif`. Imagine now recognizes raw photos by their content and asks for another file. Actions, batches, including lens correction, and the command line leave the raw photo alone and say so.
- **Exports keep your originals** — Exporting several files to a folder no longer replaces a raw photo, the document's own file, a linked file or video footage. This covers Export As in several sizes, layers, artboards, layer comps, data sets, web slices, image assets and rendered video.
- **Security: remote control** — A program that controls Imagine could make it run a batch on any folder through a hand-written action step. Such steps are now refused. It could also read a color profile in the folder Imagine was started from, and change the default type styles; both are closed. Normal use of actions is not affected.
- **Raw photos** — Raw Defaults can start from Camera Look, close to the colors and tones of the camera's own JPEG. In a series, G switches to a grid. Filter by rating, label, date, camera or lens, and keep presets for Save Images.
- **Type** — Search fonts by typing a few letters of the family and style. The Paragraph panel has bulleted and numbered list buttons. Edit › Transform › Warp works on editable type.
- **Transform** — `Ctrl+Alt+T` transforms a copy, and `Ctrl+Alt+Shift+T` repeats the transform on another copy. The preview takes blend modes into account, and moving a layer in a large document viewed whole is much faster.
- **Layers** — Drag along the eyes to show or hide several rows. Drop Smart Filters on any layer. A PSD Smart Filter that Imagine cannot render keeps its effect.
- **View** — View › Rotate View Left and Right turn the view by 15°. Detach the options bar and place it where you like, or make it narrow. Navigator pans and zooms with the mouse and the keyboard.
- **Remove Background** — The Contextual Task Bar then fills the background, paints the mask or adjusts how it is shown.
- **Files** — Photoshop Raw files open. Camera files with unreadable sensor data open with the camera's preview. Export As keeps named presets. Saving over a file keeps its tags and extended permissions on Linux and macOS. WebP files are saved again as they came: lossless, or at their estimated quality.
- **CMYK, Lab, Indexed Color and 32 bits** — More tools paint and compare the exact values of the document.
- **Dialogs** — Out-of-range values are brought back to the nearest allowed value with an alert. Alt + Reset restores factory values in filter dialogs. The Crop fields and the type size read both a dot and a comma.
- **Actions** — More `.atn` steps are played, including Trim, Defringe, Stack Mode, layer locks and links, Shadows/Highlights and Select Sky. Drag rows to move, copy or delete them.
- **Command line** — `imagine-cli run` plays a file of commands in the open window.

Some results change to match PhotoCraft. Centered or right-aligned text ending in spaces may move slightly when redrawn, and the 32-bit Pencil tip is slightly smaller. A document opens at the zoom step that shows it whole. Documents with video layers no longer overwrite their PSD, PSB or TIFF: Save proposes the `.imagine` format.

Files saved by version 0.47.0 open unchanged. In the other direction, version 0.47.0 refuses a file whose embedded raw photo uses Camera Look and says it is damaged. It also does not know that a shape has no fill, and cannot edit text that uses the new bullets. Open those files in 0.48.0.

Saved PSD files have not been opened in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.48.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.48.0/todo.md) (in French).

## Français

Imagine 0.48.0 empêche Enregistrer d'écraser certaines photos RAW, ferme un accès de trop dans le pilotage externe, ajoute des paramètres RAW par défaut, la recherche de police et les boutons de liste, et rapproche de PhotoCraft et de Photoshop des centaines d'outils, de boîtes et de fichiers.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.48.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.48.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.48.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.48.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.48.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Les photos RAW ne sont plus jamais écrasées** — Enregistrer remplaçait une photo RAW dont le nom finissait par `.tif` ou `.png`, par exemple `photo.tif`. Imagine reconnaît maintenant une photo RAW à son contenu et demande un autre fichier. Les actions, les lots, y compris la correction de l'objectif, et la ligne de commande laissent la photo RAW intacte et le disent.
- **Les exportations gardent vos originaux** — Exporter plusieurs fichiers dans un dossier ne remplace plus une photo RAW, le fichier du document, un fichier lié ni un métrage. C'est vrai pour Exporter sous en plusieurs tailles, les calques, les plans de travail, les compositions de calques, les ensembles de données, les tranches web, les fichiers d'image du Générateur et le rendu vidéo.
- **Sécurité : pilotage externe** — Un programme qui pilote Imagine pouvait lui faire lancer un traitement par lots sur n'importe quel dossier, par une étape d'action écrite à la main. Ces étapes sont maintenant refusées. Il pouvait aussi lire un profil couleur dans le dossier où Imagine a été lancé, et changer les styles de texte par défaut ; ces deux accès sont fermés. L'usage normal des actions n'est pas concerné.
- **Photos RAW** — Les paramètres RAW par défaut peuvent partir du Rendu de l'appareil photo, proche des couleurs et des tons du JPEG de l'appareil. Dans une série, G passe en grille. Filtrez par note, étiquette, date, appareil ou objectif, et gardez des préréglages pour Enregistrer les images.
- **Texte** — Cherchez une police en tapant quelques lettres de la famille et du style. Le panneau Paragraphe a des boutons de liste à puces et numérotée. Édition › Transformation › Déformation marche sur un texte modifiable.
- **Transformation** — `Ctrl+Alt+T` transforme une copie, et `Ctrl+Alt+Maj+T` répète la transformation sur une autre copie. L'aperçu tient compte des modes de fusion, et déplacer un calque dans un grand document visible en entier est bien plus rapide.
- **Calques** — Glissez le long des yeux pour afficher ou masquer plusieurs lignes. Déposez des filtres dynamiques sur n'importe quel calque. Un filtre dynamique de PSD qu'Imagine ne sait pas calculer garde son effet.
- **Affichage** — Affichage › Rotation de la vue vers la gauche et vers la droite tournent la vue de 15°. Détachez la barre d'options et posez-la où vous voulez, ou rendez-la étroite. Navigation déplace et zoome la vue à la souris et au clavier.
- **Supprimer l'arrière-plan** — La barre des tâches contextuelle remplit ensuite l'arrière-plan, retouche le masque au pinceau ou règle son affichage.
- **Fichiers** — Les fichiers Photoshop Raw s'ouvrent. Une photo RAW aux données de capteur illisibles s'ouvre avec l'aperçu de l'appareil. Exporter sous garde des préréglages nommés. Enregistrer par-dessus un fichier garde ses étiquettes et ses droits d'accès étendus sous Linux et macOS. Un WebP s'enregistre comme il est venu : sans perte, ou à sa qualité estimée.
- **CMJN, Lab, Couleurs indexées et 32 bits** — Davantage d'outils peignent et comparent les valeurs exactes du document.
- **Boîtes** — Une valeur hors plage est ramenée à la plus proche, avec une alerte. Alt + Réinitialiser rend les valeurs d'usine dans les boîtes de filtre. Le Recadrage et le Corps du texte lisent le point et la virgule.
- **Actions** — Davantage d'étapes `.atn` se jouent, dont Rogner, Supprimer la frange, les modes d'empilement, les verrous et liens de calques, Tons foncés/Tons clairs et Sélectionner le ciel. Glissez une ligne pour la déplacer, la dupliquer ou la supprimer.
- **Ligne de commande** — `imagine-cli run` joue un fichier de commandes dans la fenêtre ouverte.

Certains résultats changent pour suivre PhotoCraft. Un texte centré ou aligné à droite qui finit par des espaces peut se déplacer un peu quand il est redessiné, et la pointe du Crayon en 32 bits est un peu plus petite. Un document s'ouvre au palier de zoom qui le montre en entier. Un document avec des calques vidéo n'écrase plus son PSD, PSB ou TIFF : Enregistrer propose le format `.imagine`.

Les fichiers enregistrés par la version 0.47.0 s'ouvrent sans changement. Dans l'autre sens, la version 0.47.0 refuse un fichier dont une photo RAW incorporée utilise le Rendu de l'appareil photo, et le dit endommagé. Elle ne sait pas non plus qu'une forme est sans fond, et ne peut pas modifier un texte aux nouvelles puces. Ouvrez ces fichiers dans la 0.48.0.

Les PSD enregistrés n'ont pas été ouverts dans Photoshop, et le paquet Windows n'a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.48.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.48.0/todo.md).

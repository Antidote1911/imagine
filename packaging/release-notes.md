Imagine 0.29.0 brings custom textures to the Filter Gallery and keeps more layers editable when you exchange PSD, PSB and TIFF files with Photoshop.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.29.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.29.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.29.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.29.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.29.0/packaging/arch/PKGBUILD).

## What's new

- **Filter Gallery** — To put all 47 effects in the Filter menu, open Preferences › Plugins and enable **Show all Filter Gallery groups and names**. Each effect remembers its own settings. The gallery keeps your stack separately.
- **Custom textures** — Load an image in Glass, Texturizer, Conté Crayon, Underpainting or Rough Pastels. Imagine embeds a grayscale copy. If Photoshop recalculates the effect, it uses the standard texture selected as a fallback.
- **Smart Filters** — Imagine now recognizes both short and long Photoshop names for all 47 effects. Chrome, Halftone Pattern, Watercolor, Fresco and other filters more closely match Photoshop. Grain and fine textures can still differ.
- **Frames and shapes** — Create frames that remain editable in Photoshop and PhotoCraft. Edit gradient and pattern strokes and draw a single outline around overlapping shapes. Curved edges may render differently.
- **Color Lookup** — PSD and PSB files now include the ICC profile Photoshop needs to render 3D LUTs. If you have an older file that still contains the table, open it in Imagine and save a copy to restore a missing profile.
- **Layered TIFF** — Imagine can read more Photoshop TIFF files saved with Intel byte order and RLE or ZIP compression, including type, artboards, adjustments, masks and embedded Smart Objects.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.29.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.29.0/todo.md) (in French).

## Français

Imagine 0.29.0 permet de charger vos propres textures dans la Galerie de filtres et conserve davantage de calques modifiables lors des échanges de fichiers PSD, PSB et TIFF avec Photoshop.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.29.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.29.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.29.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.29.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.29.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Galerie de filtres** — Pour retrouver les 47 effets dans le menu Filtre, ouvrez Préférences › Modules externes et cochez **Afficher tous les groupes et noms de la Galerie de filtres**. Chaque effet retrouve ses réglages et la galerie garde votre pile séparément.
- **Textures personnalisées** — Chargez une image dans Verre, Placage de texture, Crayon Conté, Sous-couche ou Pastels. Imagine en incorpore une copie en niveaux de gris. Si Photoshop recalcule l’effet, il utilise la texture standard choisie comme solution de repli.
- **Filtres dynamiques** — Imagine reconnaît désormais les noms courts et longs des 47 effets de Photoshop. Le rendu de Chrome, Motif de demi-teintes, Aquarelle, Fresque et d’autres filtres se rapproche de Photoshop. Le grain et les textures fines peuvent encore différer.
- **Cadres et formes** — Créez des cadres qui restent modifiables dans Photoshop et PhotoCraft. Modifiez les contours en dégradé ou en motif et tracez le contour commun de formes superposées. Le lissage des courbes peut varier.
- **Correspondance de couleurs** — Les PSD et PSB incluent le profil ICC dont Photoshop a besoin pour afficher l’effet des tables 3D. Si un ancien fichier contient encore la table, ouvrez-le dans Imagine et enregistrez une copie pour rétablir le profil manquant.
- **TIFF à calques** — Imagine lit davantage de fichiers Photoshop enregistrés en ordre Intel avec compression RLE ou ZIP, notamment les textes, plans de travail, réglages, masques et objets dynamiques incorporés.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.29.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.29.0/todo.md).

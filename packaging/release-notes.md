Imagine 0.41.0 adds Frequency Separation for skin retouching, and makes vector masks, paths and actions behave more like Photoshop.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.41.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.41.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.41.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.41.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.41.0/packaging/arch/PKGBUILD).

## What's new

- **Frequency Separation** — Filter › Other › Frequency Separation… splits a photo into a Low Frequency layer for color and tone and a High Frequency layer for skin texture. Drag on the preview to set the radius, and choose Gaussian, Median or Bilateral. Your original layer stays untouched below. Press Ctrl+Alt+H to switch between the two layers.
- **Vector masks** — Ctrl-click a vector mask thumbnail to load it as a selection, Shift-click to turn it off, or click the link icon to unlink it. A fill layer created while a path is active is masked by that path.
- **Paths** — The path tools show and edit the work path without selecting it in the Paths panel. Ctrl+Enter turns it into a selection and hides it.
- **Snapping** — Objects snap to the edges and center of the current selection.
- **Camera Raw Filter** — It now follows the tone curve of the document profile, so results change in ProPhoto RGB, Adobe RGB and linear sRGB documents. Smart filters from earlier versions keep their look.
- **Actions** — Fill and adjustment layers made with the button in the Layers panel are recorded.
- **Command line** — Named settings now cover Scatter, Shear, the blur gallery, Lighting Effects, the Filter Gallery and Camera Raw.

Imagine 0.40.0 and earlier cannot read a Camera Raw smart filter that this version saves in a ProPhoto RGB, Adobe RGB or linear sRGB document.

Recorded actions have not been played in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.41.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.41.0/todo.md) (in French).

## Français

Imagine 0.41.0 apporte la séparation de fréquences pour retoucher la peau, et rapproche les masques vectoriels, les tracés et les actions de Photoshop.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.41.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.41.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.41.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.41.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.41.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Séparation de fréquences** — Filtre › Divers › Séparation de fréquences… partage une photo en deux calques : Basse fréquence pour les couleurs et le teint, Haute fréquence pour le grain de peau. Glissez sur l’aperçu pour régler le rayon, et choisissez Gaussien, Médian ou Bilatéral. Le calque d’origine reste intact dessous. Ctrl+Alt+H passe d’un calque à l’autre.
- **Masques vectoriels** — Ctrl + clic sur la vignette récupère le masque comme sélection, Maj + clic le désactive, un clic sur le lien le délie. Un calque de remplissage créé avec un tracé actif est masqué par ce tracé.
- **Tracés** — Les outils de tracé montrent et modifient le tracé de travail sans le sélectionner dans le panneau Tracés. Ctrl + Entrée en fait une sélection et le cache.
- **Magnétisme** — Les objets s’alignent sur les bords et le centre de la sélection en cours.
- **Filtre Camera Raw** — Il suit maintenant la courbe du profil du document : le rendu change donc en ProPhoto, en Adobe RVB et en sRVB linéaire. Les filtres dynamiques des versions précédentes gardent leur aspect.
- **Actions** — Les calques de remplissage et de réglage créés par le bouton du panneau Calques sont enregistrés.
- **Ligne de commande** — Les réglages nommés couvrent aussi Dispersion, Cisaillement, la galerie de flous, Eclairage, la Galerie de filtres et Camera Raw.

Imagine 0.40.0 et les versions précédentes ne savent pas relire un filtre dynamique Camera Raw enregistré par cette version dans un document ProPhoto, Adobe RVB ou sRVB linéaire.

Les actions enregistrées n’ont pas été jouées dans Photoshop, et le paquet Windows n’a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.41.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.41.0/todo.md).

Imagine 0.40.0 repairs the Flame, Picture Frame, Tree and Lighting Effects dialogs on Linux, runs natively on Wayland from its AppImage, and lets other programs drive it.

[Version française plus bas](#français)

## Downloads

| Platform | File | Getting started |
| --- | --- | --- |
| Windows installer | `Imagine-0.40.0-windows-x64-setup.exe` | Install for your account without administrator rights. You can also use Help › Check for Updates… in Imagine. |
| Windows portable | `Imagine-0.40.0-windows-x64.zip` | Unzip the folder and run `imagine.exe`. |
| Linux | `Imagine-0.40.0-linux-x86_64.AppImage` | Run `chmod +x Imagine-0.40.0-linux-x86_64.AppImage`, then open the file. |
| Beauty retouch plug-in | `beauty-retouch.wasm` | Install it from Plugins › Manage Plugins…, then open Filter › Plug-ins. |

Arch Linux users can build `imagine-git` with the [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.40.0/packaging/arch/PKGBUILD).

## What's new

- **Dialogs on Linux** — Flame, Picture Frame and Tree could open as a black window, and the light handles of Lighting Effects could cover their dialog and stop you from moving it. The same fix applies to every dialog that lets you click or drag on the image.
- **AppImage** — It now includes the Wayland parts of Qt, so it no longer goes through XWayland. Percent signs in the options bar are no longer cut off.
- **Driving Imagine** — `imagine-cli serve` and `imagine-cli mcp` let a script or an assistant edit images without a window; `imagine --control` drives an open one. Nothing listens unless you ask for it, and files stay within the folders you allow. See [the guide](https://github.com/Antidote1911/imagine/blob/v0.40.0/docs/features.md#driving-imagine-from-another-program).
- **Command line** — Commands accept named settings such as `{"radius":2}`. Shell completions and manual pages are included.
- **Type** — Paragraph styles can hold character formatting, and documents keep their own default styles. CMYK inks of PSD type stay exact.
- **Shapes and layers** — Choose no color, a color or a gradient from the shape bar. Snapping follows artboards, letters and the path of a stroked shape.
- **Transform and Warp** — Smart objects are previewed without their filters while you transform them, with a notice. Imagine asks before another warp grid discards the points you moved.
- **Artboards** — The area around them is dark by default, and an artboard copied to another document is placed beside what is already there.

The new recorded steps have not been played in Photoshop, and the Windows package has not been opened by hand.

The optional Linux and Windows `*-symbols.zip` files are for [offline crash analysis](https://github.com/Antidote1911/imagine/blob/v0.40.0/docs/building.md). You can run Imagine without them.

Keep copies of your originals. See [known limitations](https://github.com/Antidote1911/imagine/blob/v0.40.0/todo.md) (in French).

## Français

Imagine 0.40.0 répare les boîtes Flamme, Cadre photo, Arbre et Eclairage sous Linux, fait tourner l’AppImage directement sous Wayland et se laisse piloter par d’autres programmes.

### Téléchargements

| Plateforme | Fichier | Mise en route |
| --- | --- | --- |
| Installateur Windows | `Imagine-0.40.0-windows-x64-setup.exe` | Installez Imagine sans droits d'administrateur. Vous pouvez aussi passer par Aide › Rechercher les mises à jour… |
| Windows portable | `Imagine-0.40.0-windows-x64.zip` | Décompressez l'archive et lancez `imagine.exe`. |
| Linux | `Imagine-0.40.0-linux-x86_64.AppImage` | Exécutez `chmod +x Imagine-0.40.0-linux-x86_64.AppImage`, puis ouvrez le fichier. |
| Module de retouche beauté | `beauty-retouch.wasm` | Installez-le via Modules externes › Gérer les modules externes…, puis ouvrez Filtre › Modules externes. |

Sur Arch Linux, le [PKGBUILD](https://github.com/Antidote1911/imagine/blob/v0.40.0/packaging/arch/PKGBUILD) permet de construire le paquet `imagine-git`.

### Nouveautés

- **Boîtes de dialogue sous Linux** — Flamme, Cadre photo et Arbre pouvaient s’ouvrir en noir, et les poignées d’Eclairage passer devant leur boîte et empêcher de la déplacer. La correction vaut pour toutes les boîtes où l’on clique ou glisse sur l’image.
- **AppImage** — Elle contient maintenant les modules Wayland de Qt et ne passe plus par XWayland. Les « % » de la barre d’options ne sont plus coupés.
- **Piloter Imagine** — `imagine-cli serve` et `imagine-cli mcp` permettent à un script ou à un assistant de modifier des images sans fenêtre ; `imagine --control` pilote une fenêtre ouverte. Rien n’écoute sans votre demande, et les fichiers restent dans les dossiers que vous autorisez. Voir [le guide](https://github.com/Antidote1911/imagine/blob/v0.40.0/docs/features.fr.md#piloter-imagine-depuis-un-autre-programme).
- **Ligne de commande** — Les commandes acceptent des réglages nommés, comme `{"radius":2}`. Les complétions du terminal et les pages de manuel sont fournies.
- **Texte** — Les styles de paragraphe peuvent contenir des formats de caractères, et chaque document garde ses styles par défaut. Les encres CMJN du texte d’un PSD restent exactes.
- **Formes et calques** — La barre des formes propose Aucune couleur, une couleur ou un dégradé. Le magnétisme suit les plans de travail, les lettres et le tracé d’une forme à contour.
- **Transformation et déformation** — Les objets dynamiques sont montrés sans leurs filtres pendant la transformation, avec un avis. Imagine demande avant qu’une autre grille de déformation perde les points déplacés.
- **Plans de travail** — La zone qui les entoure est sombre par défaut, et un plan copié vers un autre document se place à côté de ce qui s’y trouve.

Les nouvelles étapes d’action n’ont pas été jouées dans Photoshop, et le paquet Windows n’a pas été ouvert à la main.

Les archives facultatives `*-symbols.zip` pour Linux et Windows servent à [analyser un rapport hors ligne](https://github.com/Antidote1911/imagine/blob/v0.40.0/docs/building.fr.md). Vous pouvez utiliser Imagine sans les télécharger.

Gardez une copie de vos originaux. Consultez les [écarts connus](https://github.com/Antidote1911/imagine/blob/v0.40.0/todo.md).
